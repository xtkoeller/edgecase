#include "app/app_icon.hpp"
#include "app/audio.hpp"
#include "app/audio_config.hpp"
#include "app/camera.hpp"
#include "app/content_io.hpp"
#include "app/controls_config.hpp"
#include "app/crash_log.hpp"
#include "app/debug_ui.hpp"
#include "app/display_config.hpp"
#include "app/game_ui.hpp"
#include "app/gl_loader.hpp"
#include "app/input_driver.hpp"
#include "app/music_io.hpp"
#include "app/online_config.hpp"
#include "app/online_ui.hpp"
#include "app/renderer.hpp"
#include "app/rumble.hpp"
#include "app/session_controller.hpp"
#include "app/ui_theme.hpp"
#include "app/updater.hpp"
#include "app/user_paths.hpp"
#include "app/version.hpp"
#include "app/vfx.hpp"
#include "net/rollback.hpp"
#include "net/udp_socket.hpp"
#include "sim/input.hpp"
#include "sim/sim.hpp"
#include "sim/stage.hpp"

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <imgui.h>
#include <imgui_impl_opengl3.h>
#include <imgui_impl_sdl3.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#if defined(__linux__)
#include <unistd.h>
#endif

namespace {

void apply_window_display_mode(SDL_Window* window, edgecase::app::DisplayMode mode) noexcept {
    if (window == nullptr) {
        return;
    }
    using edgecase::app::DisplayMode;
    if (mode == DisplayMode::Windowed) {
        (void)SDL_SetWindowFullscreen(window, false);
        (void)SDL_SetWindowSize(window, 1280, 720);
        (void)SDL_SetWindowPosition(window, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
        return;
    }
    if (mode == DisplayMode::Fullscreen) {
        const SDL_DisplayID did = SDL_GetDisplayForWindow(window);
        const SDL_DisplayMode* desktop = (did != 0u) ? SDL_GetDesktopDisplayMode(did) : nullptr;
        (void)SDL_SetWindowFullscreenMode(window, desktop);
        (void)SDL_SetWindowFullscreen(window, true);
        return;
    }
    // BorderlessFullscreen: nullptr fullscreen mode uses desktop borderless fullscreen in SDL3
    (void)SDL_SetWindowFullscreenMode(window, nullptr);
    (void)SDL_SetWindowFullscreen(window, true);
}

}  // namespace

int main(int argc, char** argv) {
    using namespace edgecase::app;
    using namespace edgecase::sim;

    int smoke_test_frames = 0;
    std::string capture_roster_path{};
    std::string capture_items_dir{};
    std::string capture_stages_dir{};
    std::string capture_thumbnails_dir{};
    std::string capture_angle = "threequarter";
    int capture_slot = -1;
    std::string cli_server_override{};
    std::string cli_name_override{};
    std::string cli_manifest_url_override{};
    bool no_update_check = false;
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--version") == 0) {
            std::printf(
                "edgecase %.*s (%.*s)\n",
                static_cast<int>(current_app_version().size()), current_app_version().data(),
                static_cast<int>(current_platform_key().size()), current_platform_key().data());
            return 0;
        } else if (std::strcmp(argv[i], "--smoke-test-frames") == 0 && i + 1 < argc) {
            smoke_test_frames = std::atoi(argv[++i]);
            if (smoke_test_frames < 1) {
                smoke_test_frames = 1;
            }
        } else if (std::strcmp(argv[i], "--capture-roster") == 0 && i + 1 < argc) {
            capture_roster_path = argv[++i];
        } else if (std::strcmp(argv[i], "--capture-items-showcase") == 0 && i + 1 < argc) {
            capture_items_dir = argv[++i];
        } else if (std::strcmp(argv[i], "--capture-stages-showcase") == 0 && i + 1 < argc) {
            capture_stages_dir = argv[++i];
        } else if (std::strcmp(argv[i], "--capture-thumbnails") == 0 && i + 1 < argc) {
            capture_thumbnails_dir = argv[++i];
        } else if (std::strcmp(argv[i], "--capture-angle") == 0 && i + 1 < argc) {
            capture_angle = argv[++i];
        } else if (std::strcmp(argv[i], "--capture-slot") == 0 && i + 1 < argc) {
            capture_slot = std::atoi(argv[++i]);
        } else if (std::strcmp(argv[i], "--server") == 0 && i + 1 < argc) {
            cli_server_override = argv[++i];
        } else if (std::strcmp(argv[i], "--name") == 0 && i + 1 < argc) {
            cli_name_override = argv[++i];
        } else if (std::strcmp(argv[i], "--update-manifest-url") == 0 && i + 1 < argc) {
            cli_manifest_url_override = argv[++i];
        } else if (std::strcmp(argv[i], "--no-update-check") == 0) {
            no_update_check = true;
        }
    }

    const bool headless_cli =
        (smoke_test_frames > 0 || !capture_roster_path.empty() || !capture_items_dir.empty() ||
         !capture_stages_dir.empty() || !capture_thumbnails_dir.empty());

    // Keep mixed wired & wireless controllers polling cleanly across Linux/Windows.
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI, "1");

    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD | SDL_INIT_AUDIO)) {
        std::fprintf(stderr, "[edgecase] SDL_Init failed: %s\n", SDL_GetError());
        return 1;
    }

    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
    SDL_GL_SetAttribute(SDL_GL_MULTISAMPLEBUFFERS, 1);
    SDL_GL_SetAttribute(SDL_GL_MULTISAMPLESAMPLES, 4);

    SDL_WindowFlags win_flags = SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY;
    if (headless_cli) {
        win_flags |= SDL_WINDOW_HIDDEN;
    }

#if EDGECASE_ENABLE_STUDIO
    constexpr const char* kWindowTitle = "Edgecase — Playable Studio";
#else
    constexpr const char* kWindowTitle = "Edgecase";
#endif

    SDL_Window* window = SDL_CreateWindow(kWindowTitle, 1280, 720, win_flags);
    if (window == nullptr) {
        // Retry without MSAA if driver rejects 4x samples
        SDL_GL_SetAttribute(SDL_GL_MULTISAMPLEBUFFERS, 0);
        SDL_GL_SetAttribute(SDL_GL_MULTISAMPLESAMPLES, 0);
        window = SDL_CreateWindow(kWindowTitle, 1280, 720, win_flags);
    }
    if (window == nullptr) {
        std::fprintf(stderr, "[edgecase] SDL_CreateWindow failed: %s\n", SDL_GetError());
        SDL_Quit();
        return 1;
    }

    if (!headless_cli) {
        AppIconRgba icon_rgba = generate_brutalist_prism_icon_rgba(64);
        if (icon_rgba.width > 0 && icon_rgba.height > 0 && !icon_rgba.pixels.empty()) {
            SDL_Surface* icon_surf = SDL_CreateSurfaceFrom(
                icon_rgba.width,
                icon_rgba.height,
                SDL_PIXELFORMAT_RGBA32,
                icon_rgba.pixels.data(),
                icon_rgba.width * 4);
            if (icon_surf != nullptr) {
                (void)SDL_SetWindowIcon(window, icon_surf);
                SDL_DestroySurface(icon_surf);
            }
        }
    }

    SDL_GLContext gl_ctx = SDL_GL_CreateContext(window);
    if (gl_ctx == nullptr) {
        std::fprintf(stderr, "[edgecase] SDL_GL_CreateContext failed: %s\n", SDL_GetError());
        SDL_DestroyWindow(window);
        SDL_Quit();
        return 1;
    }

    SDL_GL_MakeCurrent(window, gl_ctx);
    SDL_GL_SetSwapInterval(headless_cli ? 0 : 1);

    if (!load_gl_functions()) {
        std::fprintf(stderr, "[edgecase] Failed to load OpenGL 3.3 Core functions.\n");
        SDL_GL_DestroyContext(gl_ctx);
        SDL_DestroyWindow(window);
        SDL_Quit();
        return 1;
    }

    UserConfigPaths user_paths{};
    std::string imgui_ini_storage{};
    const std::string self_exe_path = (!headless_cli) ? current_executable_path() : std::string{};
    if (!headless_cli) {
        cleanup_stale_backup_binary(self_exe_path);
        user_paths = resolve_runtime_user_config_paths();
        install_crash_handlers(user_paths.crash_log_path);
        (void)migrate_legacy_file_if_missing("edgecase_controls.json", user_paths.controls_json);
        (void)migrate_legacy_file_if_missing("edgecase_online.json", user_paths.online_json);
        (void)migrate_legacy_file_if_missing("edgecase_audio.json", user_paths.audio_json);
        (void)migrate_legacy_file_if_missing("imgui.ini", user_paths.imgui_ini);
        imgui_ini_storage = user_paths.imgui_ini;
    }

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ui::disable_imgui_nav_windowing_shortcuts(ImGui::GetCurrentContext());
    ImGui::GetIO().IniFilename = (headless_cli || imgui_ini_storage.empty())
                                     ? nullptr
                                     : imgui_ini_storage.c_str();
    LabUiState ui{};
    const float pixel_density = headless_cli
                                    ? 1.0f
                                    : std::clamp(SDL_GetWindowPixelDensity(window), 1.0f, 2.5f);
    ui::apply_edgecase_theme(ui.fonts, pixel_density);
    ImGui_ImplSDL3_InitForOpenGL(window, gl_ctx);
    ImGui_ImplOpenGL3_Init("#version 330");

    TelemetryRenderer renderer{};
    if (!renderer.init()) {
        std::fprintf(stderr, "[edgecase] TelemetryRenderer init failed.\n");
        ImGui_ImplOpenGL3_Shutdown();
        ImGui_ImplSDL3_Shutdown();
        ImGui::DestroyContext();
        SDL_GL_DestroyContext(gl_ctx);
        SDL_DestroyWindow(window);
        SDL_Quit();
        return 1;
    }
    for (std::size_t i = 0u; i < TelemetryRenderer::kPortraitCount; ++i) {
        ui.fighter_portrait_tex[i] =
            renderer.fighter_portrait_gl_tex(static_cast<CharacterId>(i));
    }
    for (std::size_t i = 0u; i < TelemetryRenderer::kStageThumbCount; ++i) {
        ui.stage_thumb_tex[i] =
            renderer.stage_thumb_gl_tex(static_cast<StageId>(i));
    }

    if (!capture_items_dir.empty()) {
        const SimRules& cap_rules = default_rules();
        int vp_w = 1280;
        int vp_h = 720;
        SDL_GetWindowSizeInPixels(window, &vp_w, &vp_h);
        if (vp_w <= 0 || vp_h <= 0) {
            vp_w = 1280;
            vp_h = 720;
        }
        std::vector<uint8_t> raw_pixels(static_cast<std::size_t>(vp_w) * static_cast<std::size_t>(vp_h) * 4u);
        RenderOverlays no_ov{};

        auto render_and_save = [&](const std::string& filename,
                                   const GameState& gs,
                                   const EditorVisualHighlights& hi,
                                   const CameraConfig& ccfg,
                                   uint32_t rtick) -> bool {
            ArenaCamera cam{};
            cam.set_config(ccfg);
            cam.update(gs, cap_rules.stage(StageId::Arena), 0.0f);
            for (int rf = 0; rf < 2; ++rf) {
                renderer.render(gs, cap_rules, cam, vp_w, vp_h, no_ov, rtick, hi, nullptr, 0.5f);
                SDL_GL_SwapWindow(window);
            }
            renderer.render(gs, cap_rules, cam, vp_w, vp_h, no_ov, rtick, hi, nullptr, 0.5f);
            glFinish();
            glPixelStorei(GL_PACK_ALIGNMENT, 1);
            glReadBuffer(GL_BACK);
            glReadPixels(0, 0, vp_w, vp_h, GL_RGBA, GL_UNSIGNED_BYTE, raw_pixels.data());
            SDL_Surface* surf = SDL_CreateSurface(vp_w, vp_h, SDL_PIXELFORMAT_RGBA32);
            bool ok = false;
            if (surf != nullptr) {
                const std::size_t row_bytes = static_cast<std::size_t>(vp_w) * 4u;
                uint8_t* dst_base = static_cast<uint8_t*>(surf->pixels);
                for (int y = 0; y < vp_h; ++y) {
                    const uint8_t* src_row = raw_pixels.data() + static_cast<std::size_t>(vp_h - 1 - y) * row_bytes;
                    uint8_t* dst_row = dst_base + static_cast<std::size_t>(y) * static_cast<std::size_t>(surf->pitch);
                    std::memcpy(dst_row, src_row, row_bytes);
                }
                const std::string full_path = capture_items_dir + "/" + filename;
                ok = SDL_SaveBMP(surf, full_path.c_str());
                SDL_DestroySurface(surf);
            }
            return ok;
        };

        EditorVisualHighlights hi{};
        hi.player_color_slots = {1u, 5u, 0u, 2u, 4u, 3u};

        // Shot 1: Sheet A lineup (DataCrate, PrismBlade, ArcBlaster, PulseMine)
        {
            GameState gs{};
            gs.frame = 36u;
            gs.stage.stage_id = static_cast<uint8_t>(StageId::Arena);
            const std::array<ItemKind, 4> kinds = {
                ItemKind::DataCrate, ItemKind::PrismBlade, ItemKind::ArcBlaster, ItemKind::PulseMine};
            const std::array<int, 4> xs = {-300, -100, 100, 300};
            for (std::size_t k = 0u; k < 4u; ++k) {
                gs.items[k].kind = kinds[k];
                gs.items[k].phase = (kinds[k] == ItemKind::PulseMine) ? ItemPhase::Armed : ItemPhase::Grounded;
                gs.items[k].pos = Vec2{Fixed32::from_ratio(xs[k], 100), Fixed32::zero()};
                gs.items[k].timer = (kinds[k] == ItemKind::PulseMine) ? 1100u : 600u;
                gs.items[k].flags = (kinds[k] == ItemKind::PulseMine) ? kItemFlagArmedLive : 0u;
            }
            CameraConfig ccfg{};
            ccfg.orbit_mode = true;
            ccfg.orbit_target = Vec3f{0.0f, 0.55f, 0.0f};
            ccfg.orbit_yaw_rad = 0.28f;
            ccfg.orbit_pitch_rad = 0.22f;
            ccfg.orbit_distance = 6.8f;
            (void)render_and_save("items_sheet_a.bmp", gs, hi, ccfg, 18u);
        }

        // Shot 2: Sheet B lineup (VoidBomb, MendCore, OverclockShard, SingularityCore)
        {
            GameState gs{};
            gs.frame = 36u;
            gs.stage.stage_id = static_cast<uint8_t>(StageId::Arena);
            const std::array<ItemKind, 4> kinds = {
                ItemKind::VoidBomb, ItemKind::MendCore, ItemKind::OverclockShard, ItemKind::SingularityCore};
            const std::array<int, 4> xs = {-300, -100, 100, 300};
            for (std::size_t k = 0u; k < 4u; ++k) {
                gs.items[k].kind = kinds[k];
                gs.items[k].phase = (kinds[k] == ItemKind::VoidBomb) ? ItemPhase::Armed : ItemPhase::Grounded;
                gs.items[k].pos = Vec2{Fixed32::from_ratio(xs[k], 100), Fixed32::zero()};
                gs.items[k].timer = (kinds[k] == ItemKind::VoidBomb) ? 140u : 600u;
            }
            CameraConfig ccfg{};
            ccfg.orbit_mode = true;
            ccfg.orbit_target = Vec3f{0.0f, 0.52f, 0.0f};
            ccfg.orbit_yaw_rad = 0.28f;
            ccfg.orbit_pitch_rad = 0.22f;
            ccfg.orbit_distance = 6.8f;
            (void)render_and_save("items_sheet_b.bmp", gs, hi, ccfg, 18u);
        }

        // Shot 3: Fighters wielding PrismBlade + ArcBlaster (with live magenta ArcBolt!) + Overclock aura + armed SingularityCore
        {
            GameState gs{};
            gs.frame = 48u;
            gs.stage.stage_id = static_cast<uint8_t>(StageId::Arena);
            // P0 Vanguard swinging PrismBlade
            gs.fighters[0].active = 1u;
            gs.fighters[0].grounded = 1u;
            gs.fighters[0].facing = 1;
            gs.fighters[0].character_id = CharacterId::Base;
            gs.fighters[0].action_state = ActionState::Attack;
            gs.fighters[0].active_move_id = static_cast<uint16_t>(MoveId::ForwardStrong);
            gs.fighters[0].state_frame = 11u;
            gs.fighters[0].pos = Vec2{Fixed32::from_ratio(-420, 100), Fixed32::zero()};
            gs.fighters[0].held_item = 0;
            gs.fighters[0].item_flags = kFighterItemFlagHoldingBlade;
            gs.items[0].kind = ItemKind::PrismBlade;
            gs.items[0].phase = ItemPhase::Held;
            gs.items[0].owner = 0;

            // P1 Striker aiming ArcBlaster with live ArcBolt streaking out
            gs.fighters[1].active = 1u;
            gs.fighters[1].grounded = 1u;
            gs.fighters[1].facing = 1;
            gs.fighters[1].character_id = CharacterId::Striker;
            gs.fighters[1].action_state = ActionState::Idle;
            gs.fighters[1].pos = Vec2{Fixed32::from_ratio(-120, 100), Fixed32::zero()};
            gs.fighters[1].held_item = 1;
            gs.items[1].kind = ItemKind::ArcBlaster;
            gs.items[1].phase = ItemPhase::Held;
            gs.items[1].owner = 1;
            gs.projectiles[0].active = 1u;
            gs.projectiles[0].owner = 1;
            gs.projectiles[0].facing = 1;
            gs.projectiles[0].move_id = kProjMoveIdArcBolt;
            gs.projectiles[0].flags = make_proj_flags(CharacterId::Striker, 0u);
            gs.projectiles[0].pos = Vec2{Fixed32::from_ratio(45, 100), Fixed32::from_ratio(112, 100)};
            gs.projectiles[0].vel = Vec2{Fixed32::from_ratio(72, 100), Fixed32::zero()};

            // P2 Blitz glowing with Overclock aura holding DataCrate
            gs.fighters[2].active = 1u;
            gs.fighters[2].grounded = 1u;
            gs.fighters[2].facing = -1;
            gs.fighters[2].character_id = CharacterId::Blitz;
            gs.fighters[2].action_state = ActionState::Idle;
            gs.fighters[2].pos = Vec2{Fixed32::from_ratio(440, 100), Fixed32::zero()};
            gs.fighters[2].overclock_frames = 360u;
            gs.fighters[2].held_item = 2;
            gs.items[2].kind = ItemKind::DataCrate;
            gs.items[2].phase = ItemPhase::Held;
            gs.items[2].owner = 2;

            // Live armed SingularityCore pulling in center-right
            gs.items[3].kind = ItemKind::SingularityCore;
            gs.items[3].phase = ItemPhase::Armed;
            gs.items[3].timer = 110u;
            gs.items[3].pos = Vec2{Fixed32::from_ratio(200, 100), Fixed32::from_ratio(30, 100)};

            CameraConfig ccfg{};
            ccfg.orbit_mode = true;
            ccfg.orbit_target = Vec3f{0.2f, 1.05f, 0.0f};
            ccfg.orbit_yaw_rad = 0.24f;
            ccfg.orbit_pitch_rad = 0.14f;
            ccfg.orbit_distance = 11.4f;
            (void)render_and_save("items_held_action.bmp", gs, hi, ccfg, 24u);
        }

        const GLenum gl_err = glGetError();
        std::printf("[edgecase] items showcase captured to %s (gl_err=%u)\n",
                    capture_items_dir.c_str(), static_cast<unsigned>(gl_err));
        renderer.shutdown();
        ImGui_ImplOpenGL3_Shutdown();
        ImGui_ImplSDL3_Shutdown();
        ImGui::DestroyContext();
        SDL_GL_DestroyContext(gl_ctx);
        SDL_DestroyWindow(window);
        SDL_Quit();
        return (gl_err == GL_NO_ERROR) ? 0 : 1;
    }

    if (!capture_stages_dir.empty()) {
        const SimRules& cap_rules = default_rules();
        int vp_w = 1280;
        int vp_h = 720;
        SDL_GetWindowSizeInPixels(window, &vp_w, &vp_h);
        if (vp_w <= 0 || vp_h <= 0) {
            vp_w = 1280;
            vp_h = 720;
        }
        std::vector<uint8_t> raw_pixels(static_cast<std::size_t>(vp_w) * static_cast<std::size_t>(vp_h) * 4u);
        RenderOverlays no_ov{};
        EditorVisualHighlights hi{};
        hi.player_color_slots = {1u, 5u, 0u, 2u, 4u, 3u};

        struct StageShotSpec {
            StageId id;
            const char* filename;
            uint32_t stage_timer;
            float cam_x;
            float cam_y;
            float cam_z;
            float pitch_off;
            CharacterId c0;
            CharacterId c1;
            bool fighters_on_plats;
        };
        static constexpr std::array<StageShotSpec, 8> kShots = {{
            {StageId::Arena, "stage_0_arena.bmp", 40u, 0.0f, 1.4f, 38.0f, -2.2f, CharacterId::Base, CharacterId::Striker, false},
            {StageId::Dreamscape, "stage_1_dreamscape.bmp", 40u, 0.0f, 0.8f, 43.0f, -2.4f, CharacterId::Zephyr, CharacterId::Blitz, false},
            {StageId::FinalGrid, "stage_2_final_grid.bmp", 40u, 0.0f, 1.4f, 41.0f, -2.0f, CharacterId::Blitz, CharacterId::Base, false},
            {StageId::Spire, "stage_3_spire.bmp", 40u, 0.0f, -1.0f, 45.5f, -2.0f, CharacterId::Titan, CharacterId::Quake, false},
            {StageId::StarshipCruiser, "stage_4_starship_cruiser.bmp", 315u, -2.2f, 1.6f, 47.0f, -2.2f, CharacterId::Blitz, CharacterId::Striker, false},
            {StageId::NeonOverpass, "stage_5_neon_overpass.bmp", 391u, 0.0f, 1.0f, 43.0f, -2.2f, CharacterId::Striker, CharacterId::Base, true},
            {StageId::CalderaForge, "stage_6_caldera_forge.bmp", 245u, 0.0f, 0.4f, 44.5f, -2.2f, CharacterId::Quake, CharacterId::Titan, false},
            {StageId::CascadeGorge, "stage_7_cascade_gorge.bmp", 260u, 0.0f, 0.4f, 44.5f, -2.2f, CharacterId::Zephyr, CharacterId::Base, false},
        }};

        for (const StageShotSpec& sh : kShots) {
            const StageDef& st = cap_rules.stage(sh.id);
            GameState gs{};
            gs.frame = 60u;
            gs.stage.stage_id = static_cast<uint8_t>(sh.id);
            gs.stage.hazards_enabled = 1u;
            gs.stage.stage_timer = sh.stage_timer;

            Vec2 sp0 = sample_stage_spawn_pos(st, 0u, 2u);
            Vec2 sp1 = sample_stage_spawn_pos(st, 1u, 2u);
            if (sh.fighters_on_plats && st.platform_count >= 2u) {
                sp0 = Vec2{(st.platforms[0].x_min + st.platforms[0].x_max) / Fixed32::from_int(2), st.platforms[0].y};
                sp1 = Vec2{(st.platforms[1].x_min + st.platforms[1].x_max) / Fixed32::from_int(2), st.platforms[1].y};
            }
            gs.fighters[0].active = 1u;
            gs.fighters[0].grounded = 1u;
            gs.fighters[0].facing = 1;
            gs.fighters[0].character_id = sh.c0;
            gs.fighters[0].action_state = ActionState::Idle;
            gs.fighters[0].pos = sp0;

            gs.fighters[1].active = 1u;
            gs.fighters[1].grounded = 1u;
            gs.fighters[1].facing = -1;
            gs.fighters[1].character_id = sh.c1;
            gs.fighters[1].action_state = ActionState::Idle;
            gs.fighters[1].pos = sp1;

            CameraConfig ccfg{};
            ccfg.manual_lock = true;
            ccfg.manual_x = sh.cam_x;
            ccfg.manual_y = sh.cam_y;
            ccfg.manual_z = sh.cam_z;
            ccfg.pitch_offset_y = sh.pitch_off;
            ArenaCamera cam{};
            cam.set_config(ccfg);
            cam.update(gs, st, 0.0f);

            for (int rf = 0; rf < 2; ++rf) {
                renderer.render(gs, cap_rules, cam, vp_w, vp_h, no_ov, 24u, hi, nullptr, 1.25f);
                SDL_GL_SwapWindow(window);
            }
            renderer.render(gs, cap_rules, cam, vp_w, vp_h, no_ov, 24u, hi, nullptr, 1.25f);
            glFinish();
            glPixelStorei(GL_PACK_ALIGNMENT, 1);
            glReadBuffer(GL_BACK);
            glReadPixels(0, 0, vp_w, vp_h, GL_RGBA, GL_UNSIGNED_BYTE, raw_pixels.data());
            SDL_Surface* surf = SDL_CreateSurface(vp_w, vp_h, SDL_PIXELFORMAT_RGBA32);
            if (surf != nullptr) {
                const std::size_t row_bytes = static_cast<std::size_t>(vp_w) * 4u;
                uint8_t* dst_base = static_cast<uint8_t*>(surf->pixels);
                for (int y = 0; y < vp_h; ++y) {
                    const uint8_t* src_row = raw_pixels.data() + static_cast<std::size_t>(vp_h - 1 - y) * row_bytes;
                    uint8_t* dst_row = dst_base + static_cast<std::size_t>(y) * static_cast<std::size_t>(surf->pitch);
                    std::memcpy(dst_row, src_row, row_bytes);
                }
                const std::string full_path = capture_stages_dir + "/" + sh.filename;
                (void)SDL_SaveBMP(surf, full_path.c_str());
                SDL_DestroySurface(surf);
            }
        }

        const GLenum gl_err = glGetError();
        std::printf("[edgecase] stages showcase captured to %s (gl_err=%u)\n",
                    capture_stages_dir.c_str(), static_cast<unsigned>(gl_err));
        renderer.shutdown();
        ImGui_ImplOpenGL3_Shutdown();
        ImGui_ImplSDL3_Shutdown();
        ImGui::DestroyContext();
        SDL_GL_DestroyContext(gl_ctx);
        SDL_DestroyWindow(window);
        SDL_Quit();
        return (gl_err == GL_NO_ERROR) ? 0 : 1;
    }

    if (!capture_thumbnails_dir.empty()) {
        auto save_gl_tex_bmp = [&](uint32_t tex_id, int w, int h, const std::string& filename) -> bool {
            if (tex_id == 0u || w <= 0 || h <= 0) {
                return false;
            }
            const std::size_t row_bytes = static_cast<std::size_t>(w) * 4u;
            std::vector<uint8_t> raw(row_bytes * static_cast<std::size_t>(h));
            glBindTexture(GL_TEXTURE_2D, tex_id);
            glPixelStorei(GL_PACK_ALIGNMENT, 1);
            glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, raw.data());
            glBindTexture(GL_TEXTURE_2D, 0u);
            SDL_Surface* surf = SDL_CreateSurface(w, h, SDL_PIXELFORMAT_RGBA32);
            if (surf == nullptr) {
                return false;
            }
            uint8_t* dst_base = static_cast<uint8_t*>(surf->pixels);
            for (int y = 0; y < h; ++y) {
                const uint8_t* src_row = raw.data() + static_cast<std::size_t>(h - 1 - y) * row_bytes;
                uint8_t* dst_row = dst_base + static_cast<std::size_t>(y) * static_cast<std::size_t>(surf->pitch);
                std::memcpy(dst_row, src_row, row_bytes);
            }
            const std::string full_path = capture_thumbnails_dir + "/" + filename;
            const bool ok = SDL_SaveBMP(surf, full_path.c_str());
            SDL_DestroySurface(surf);
            return ok;
        };

        bool all_ok = renderer.thumbnails_ready();
        for (std::size_t i = 0u; i < TelemetryRenderer::kPortraitCount; ++i) {
            const uint32_t tex = renderer.fighter_portrait_gl_tex(static_cast<CharacterId>(i));
            all_ok = save_gl_tex_bmp(tex, 256, 256, "portrait_" + std::to_string(i) + ".bmp") && all_ok;
        }
        for (std::size_t i = 0u; i < TelemetryRenderer::kStageThumbCount; ++i) {
            const uint32_t tex = renderer.stage_thumb_gl_tex(static_cast<StageId>(i));
            all_ok = save_gl_tex_bmp(tex, 320, 180, "stage_" + std::to_string(i) + ".bmp") && all_ok;
        }
        glFinish();
        const GLenum gl_err = glGetError();
        std::printf("[edgecase] thumbnails captured to %s (ok=%d gl_err=%u)\n",
                    capture_thumbnails_dir.c_str(), all_ok ? 1 : 0, static_cast<unsigned>(gl_err));
        std::fflush(stdout);
        renderer.shutdown();
        ImGui_ImplOpenGL3_Shutdown();
        ImGui_ImplSDL3_Shutdown();
        ImGui::DestroyContext();
        SDL_GL_DestroyContext(gl_ctx);
        SDL_DestroyWindow(window);
        SDL_Quit();
        return (all_ok && gl_err == GL_NO_ERROR) ? 0 : 1;
    }

    if (!capture_roster_path.empty()) {
        const SimRules& cap_rules = default_rules();
        GameState cap_state{};
        cap_state.frame = 12u;
        cap_state.stage.stage_id = static_cast<uint8_t>(StageId::Arena);
        cap_state.stage.hazards_enabled = 0u;

        static constexpr std::array<CharacterId, 6> kShowcaseChars = {{
            CharacterId::Base,
            CharacterId::Striker,
            CharacterId::Blitz,
            CharacterId::Zephyr,
            CharacterId::Titan,
            CharacterId::Quake,
        }};
        static constexpr std::array<int, 6> kShowcaseX100 = {{-650, -390, -130, 130, 390, 650}};

        const bool ledgehang_shot = (capture_angle == "ledgehang");
        const bool holster_shot = (capture_angle == "holster");
        const bool civic_scale_shot = (capture_angle == "civic-scale");
        const bool civic_props_a_shot = (capture_angle == "civic-props-a");
        const bool civic_props_b_shot = (capture_angle == "civic-props-b");
        const bool fluxo_trio_shot = (capture_angle == "fluxo-trio");
        const bool fluxo_trio_front_shot = (capture_angle == "fluxo-trio-front");
        const bool fluxo_trio_side_shot = (capture_angle == "fluxo-trio-side");
        const bool fluxo_any_trio_shot = fluxo_trio_shot || fluxo_trio_front_shot || fluxo_trio_side_shot;
        const bool fluxo_props_shot = (capture_angle == "fluxo-props");
        const bool esper_slot = (capture_slot == 6);
        const bool civic_slot = (capture_slot == 7);
        const bool fluxo_slot = (capture_slot == 8);
        const bool single_slot = (capture_slot >= 0 && capture_slot < 6) || esper_slot || civic_slot || fluxo_slot;
        const StageDef& cap_arena = cap_rules.stage(StageId::Arena);
        if (civic_scale_shot) {
            // 4-fighter scale check [Vanguard, Esper, Civic, Titan] grounded at y = 0.00
            static constexpr std::array<CharacterId, 4> kScaleChars = {{
                CharacterId::Base,
                CharacterId::Esper,
                CharacterId::Civic,
                CharacterId::Titan,
            }};
            static constexpr std::array<int, 4> kScaleX100 = {{-285, -95, 95, 285}};
            for (std::size_t idx = 0u; idx < 4u; ++idx) {
                FighterState& f = cap_state.fighters[idx];
                f.active = 1u;
                f.stocks = 3u;
                f.character_id = kScaleChars[idx];
                f.grounded = 1u;
                f.facing = 1;
                f.action_state = ActionState::Idle;
                f.pos = Vec2{Fixed32::from_ratio(kScaleX100[idx], 100), Fixed32::zero()};
            }
        } else if (civic_props_a_shot) {
            // Showcase A: Civic (Pocket loaded + Slingshot ForwardAir pose), grown HoloTree, flying DroneRocket,
            // Gravity Bowling Core, and Holo-Slingshot energy pellet!
            FighterState& f = cap_state.fighters[0];
            f.active = 1u;
            f.stocks = 3u;
            f.character_id = CharacterId::Civic;
            f.grounded = 0u;
            f.facing = 1;
            f.action_state = ActionState::Attack;
            f.active_move_id = static_cast<uint16_t>(MoveId::ForwardAir);
            f.state_frame = 8u;
            f.weapon_holstered = 0x80u;
            f.pos = Vec2{Fixed32::from_ratio(-120, 100), Fixed32::from_ratio(115, 100)};

            auto& tree = cap_state.projectiles[0];
            tree.active = 1u;
            tree.owner = 0;
            tree.facing = 1;
            tree.move_id = kProjMoveIdHoloTree;
            tree.lifetime_frames = 500u;
            tree.flags = make_proj_flags(CharacterId::Civic, 0u);
            tree.pos = Vec2{Fixed32::from_ratio(260, 100), Fixed32::zero()};

            auto& rocket = cap_state.projectiles[1];
            rocket.active = 1u;
            rocket.owner = 0;
            rocket.facing = 1;
            rocket.move_id = kProjMoveIdDroneRocket;
            rocket.lifetime_frames = 80u;
            rocket.vel = Vec2{Fixed32::from_ratio(28, 100), Fixed32::zero()};
            rocket.flags = make_proj_flags(CharacterId::Civic, 0u);
            rocket.pos = Vec2{Fixed32::from_ratio(-310, 100), Fixed32::from_ratio(215, 100)};

            auto& bowl = cap_state.projectiles[2];
            bowl.active = 1u;
            bowl.owner = 0;
            bowl.facing = 1;
            bowl.move_id = kProjMoveIdBowlingCore;
            bowl.lifetime_frames = 45u;
            bowl.vel = Vec2{Fixed32::from_ratio(12, 100), Fixed32::zero()};
            bowl.flags = make_proj_flags(CharacterId::Civic, static_cast<uint8_t>(6u << 1u));
            bowl.pos = Vec2{Fixed32::from_ratio(65, 100), Fixed32::from_ratio(44, 100)};

            auto& pellet = cap_state.projectiles[3];
            pellet.active = 1u;
            pellet.owner = 0;
            pellet.facing = 1;
            pellet.move_id = kProjMoveIdSlingshot;
            pellet.lifetime_frames = 20u;
            pellet.vel = Vec2{Fixed32::from_ratio(58, 100), Fixed32::zero()};
            pellet.flags = make_proj_flags(CharacterId::Civic, 0u);
            pellet.pos = Vec2{Fixed32::from_ratio(30, 100), Fixed32::from_ratio(205, 100)};
        } else if (civic_props_b_shot) {
            // Showcase B: airborne Civic in BalloonLift (both Twin Hover-Balloons), Civic swinging Laser Hatchet
            // beside falling chipped HoloTreeFall (lifetime 14u mid-fall), and Zephyr wearing Civic's copied Hard-Hat!
            FighterState& f_bal = cap_state.fighters[0];
            f_bal.active = 1u;
            f_bal.stocks = 3u;
            f_bal.character_id = CharacterId::Civic;
            f_bal.grounded = 0u;
            f_bal.facing = 1;
            f_bal.action_state = ActionState::Attack;
            f_bal.active_move_id = static_cast<uint16_t>(MoveId::UpSpecial);
            f_bal.special_phase = 1u;
            f_bal.special_aux = 2u;
            f_bal.state_frame = 20u;
            f_bal.pos = Vec2{Fixed32::from_ratio(-315, 100), Fixed32::from_ratio(145, 100)};

            FighterState& f_zeph = cap_state.fighters[1];
            f_zeph.active = 1u;
            f_zeph.stocks = 3u;
            f_zeph.character_id = CharacterId::Zephyr;
            f_zeph.copied_character = static_cast<int8_t>(CharacterId::Civic);
            f_zeph.grounded = 1u;
            f_zeph.facing = 1;
            f_zeph.action_state = ActionState::Idle;
            f_zeph.pos = Vec2{Fixed32::from_ratio(-105, 100), Fixed32::zero()};

            FighterState& f_chop = cap_state.fighters[2];
            f_chop.active = 1u;
            f_chop.stocks = 3u;
            f_chop.character_id = CharacterId::Civic;
            f_chop.grounded = 1u;
            f_chop.facing = 1;
            f_chop.action_state = ActionState::Attack;
            f_chop.active_move_id = static_cast<uint16_t>(MoveId::DownSpecial);
            f_chop.special_phase = 2u;
            f_chop.state_frame = 9u;
            f_chop.pos = Vec2{Fixed32::from_ratio(65, 100), Fixed32::zero()};

            auto& tree_fall = cap_state.projectiles[0];
            tree_fall.active = 1u;
            tree_fall.owner = 2;
            tree_fall.facing = 1;
            tree_fall.move_id = kProjMoveIdHoloTreeFall;
            tree_fall.lifetime_frames = 14u;
            tree_fall.flags = make_proj_flags(CharacterId::Civic, 0u);
            tree_fall.pos = Vec2{Fixed32::from_ratio(205, 100), Fixed32::zero()};
        } else if (holster_shot) {
            static constexpr std::array<CharacterId, 4> kHolsterChars = {{
                CharacterId::Base,
                CharacterId::Base,
                CharacterId::Blitz,
                CharacterId::Blitz,
            }};
            static constexpr std::array<uint8_t, 4> kHolsterFlags = {{0u, 1u, 0u, 1u}};
            static constexpr std::array<int, 4> kHolsterX100 = {{-270, -90, 90, 270}};
            for (std::size_t idx = 0u; idx < 4u; ++idx) {
                FighterState& f = cap_state.fighters[idx];
                f.active = 1u;
                f.stocks = 3u;
                f.character_id = kHolsterChars[idx];
                f.grounded = 1u;
                f.facing = 1;
                f.action_state = ActionState::Idle;
                f.weapon_holstered = kHolsterFlags[idx];
                f.pos = Vec2{Fixed32::from_ratio(kHolsterX100[idx], 100), Fixed32::zero()};
            }
        } else if (esper_slot) {
            FighterState& f = cap_state.fighters[0];
            f.active = 1u;
            f.stocks = 3u;
            f.character_id = CharacterId::Esper;
            f.grounded = 1u;
            f.facing = 1;
            f.action_state = ActionState::Idle;
            f.pos = Vec2{Fixed32::zero(), Fixed32::zero()};
        } else if (fluxo_any_trio_shot) {
            // All 3 Fluxo Concept B stances side-by-side: Hydro (left), Bio (center), Pyro (right) grounded at y = 0.00
            static constexpr std::array<int, 3> kTrioX100 = {{-250, 0, 260}};
            static constexpr std::array<uint8_t, 3> kTrioForms = {{kFluxoFormHydro, kFluxoFormBio, kFluxoFormPyro}};
            for (std::size_t idx = 0u; idx < 3u; ++idx) {
                FighterState& f = cap_state.fighters[idx];
                f.active = 1u;
                f.stocks = 3u;
                f.character_id = CharacterId::Fluxo;
                f.weapon_holstered = make_fluxo_state(kTrioForms[idx], 0u);
                f.grounded = 1u;
                f.facing = 1;
                f.action_state = ActionState::Idle;
                f.pos = Vec2{Fixed32::from_ratio(kTrioX100[idx], 100), Fixed32::zero()};
            }
        } else if (fluxo_props_shot) {
            // Showcase: Bio swinging VineTether whip, Zephyr wearing copied Pyro crown, HydroStream charged lance,
            // BioDisc spinning razor ring, SolarBurst cluster, and PyroFlame embers!
            FighterState& f_bio = cap_state.fighters[0];
            f_bio.active = 1u;
            f_bio.stocks = 3u;
            f_bio.character_id = CharacterId::Fluxo;
            f_bio.weapon_holstered = make_fluxo_state(kFluxoFormBio, 0u);
            f_bio.grounded = 1u;
            f_bio.facing = 1;
            f_bio.action_state = ActionState::Attack;
            f_bio.active_move_id = static_cast<uint16_t>(MoveId::UpSpecial);
            f_bio.special_phase = 1u;
            f_bio.state_frame = 14u;
            f_bio.pos = Vec2{Fixed32::from_ratio(-285, 100), Fixed32::zero()};

            FighterState& f_zeph = cap_state.fighters[1];
            f_zeph.active = 1u;
            f_zeph.stocks = 3u;
            f_zeph.character_id = CharacterId::Zephyr;
            f_zeph.copied_character = static_cast<int8_t>(CharacterId::Fluxo);
            f_zeph.weapon_holstered = make_fluxo_state(kFluxoFormPyro, 0u);
            f_zeph.grounded = 1u;
            f_zeph.facing = 1;
            f_zeph.action_state = ActionState::Idle;
            f_zeph.pos = Vec2{Fixed32::from_ratio(240, 100), Fixed32::zero()};

            auto& hs = cap_state.projectiles[0];
            hs.active = 1u;
            hs.owner = 0;
            hs.facing = 1;
            hs.move_id = kProjMoveIdHydroStream;
            hs.lifetime_frames = 28u;
            hs.vel = Vec2{Fixed32::from_ratio(72, 100), Fixed32::zero()};
            hs.flags = make_proj_flags(CharacterId::Fluxo, kProjFlagHydroCharged);
            hs.pos = Vec2{Fixed32::from_ratio(55, 100), Fixed32::from_ratio(260, 100)};

            auto& bd = cap_state.projectiles[1];
            bd.active = 1u;
            bd.owner = 0;
            bd.facing = 1;
            bd.move_id = kProjMoveIdBioDisc;
            bd.lifetime_frames = 35u;
            bd.vel = Vec2{Fixed32::from_ratio(36, 100), Fixed32::zero()};
            bd.flags = make_proj_flags(CharacterId::Fluxo, 0u);
            bd.pos = Vec2{Fixed32::from_ratio(-45, 100), Fixed32::from_ratio(115, 100)};

            auto& sb = cap_state.projectiles[2];
            sb.active = 1u;
            sb.owner = 0;
            sb.facing = 1;
            sb.move_id = kProjMoveIdSolarBurst;
            sb.lifetime_frames = 40u;
            sb.vel = Vec2{Fixed32::from_ratio(18, 100), Fixed32::from_ratio(10, 100)};
            sb.flags = make_proj_flags(CharacterId::Fluxo, 0u);
            sb.pos = Vec2{Fixed32::from_ratio(135, 100), Fixed32::from_ratio(175, 100)};

            auto& pf = cap_state.projectiles[3];
            pf.active = 1u;
            pf.owner = 0;
            pf.facing = 1;
            pf.move_id = kProjMoveIdPyroFlame;
            pf.lifetime_frames = 9u;
            pf.vel = Vec2{Fixed32::from_ratio(34, 100), Fixed32::zero()};
            pf.flags = make_proj_flags(CharacterId::Fluxo, 0u);
            pf.pos = Vec2{Fixed32::from_ratio(105, 100), Fixed32::from_ratio(75, 100)};
        } else if (civic_slot) {
            FighterState& f = cap_state.fighters[0];
            f.active = 1u;
            f.stocks = 3u;
            f.character_id = CharacterId::Civic;
            f.grounded = 1u;
            f.facing = 1;
            f.action_state = ActionState::Idle;
            f.pos = Vec2{Fixed32::zero(), Fixed32::zero()};
        } else if (fluxo_slot) {
            FighterState& f = cap_state.fighters[0];
            f.active = 1u;
            f.stocks = 3u;
            f.character_id = CharacterId::Fluxo;
            f.weapon_holstered = make_fluxo_state(kFluxoFormHydro, 0u);
            f.grounded = 1u;
            f.facing = 1;
            f.action_state = ActionState::Idle;
            f.pos = Vec2{Fixed32::zero(), Fixed32::zero()};
        } else {
            for (std::size_t idx = 0u; idx < 6u; ++idx) {
                if (single_slot && static_cast<int>(idx) != capture_slot) {
                    continue;
                }
                if (!single_slot && ledgehang_shot && idx != 4u) {
                    continue;
                }
                FighterState& f = cap_state.fighters[idx];
                f.active = 1u;
                f.stocks = 3u;
                f.character_id = kShowcaseChars[idx];
                if (ledgehang_shot) {
                    f.grounded = 0u;
                    f.facing = cap_arena.ledges[0].facing;
                    f.action_state = ActionState::LedgeHang;
                    f.state_frame = 0u;
                    f.grabbed_ledge = 0;
                    f.pos = cap_arena.ledges[0].grab_pos;
                    cap_state.stage.ledge_occupant[0] = static_cast<int8_t>(idx);
                } else {
                    f.grounded = 1u;
                    f.facing = 1;
                    f.action_state = ActionState::Idle;
                    f.pos = Vec2{
                        single_slot ? Fixed32::zero() : Fixed32::from_ratio(kShowcaseX100[idx], 100),
                        Fixed32::zero(),
                    };
                }
            }
        }

        EditorVisualHighlights cap_hi{};
        if (holster_shot) {
            cap_hi.player_color_slots = {1u, 1u, 0u, 0u, 4u, 3u};  // Amber Vanguard pair, Cyan Blitz pair
        } else if (civic_scale_shot) {
            cap_hi.player_color_slots = {1u, 0u, 3u, 4u, 2u, 5u};  // Vanguard Amber, Esper Cyan, Civic Lime, Titan Violet
        } else if (civic_props_a_shot) {
            cap_hi.player_color_slots = {3u, 2u, 0u, 1u, 4u, 5u};  // Slot 3 lime accent for Civic
        } else if (civic_props_b_shot) {
            cap_hi.player_color_slots = {3u, 2u, 3u, 1u, 4u, 5u};  // Civic Lime, Zephyr Magenta, Civic Lime
        } else if (esper_slot) {
            cap_hi.player_color_slots = {3u, 5u, 0u, 2u, 1u, 4u};  // Slot 3 green accent for Esper
        } else if (civic_slot) {
            cap_hi.player_color_slots = {3u, 5u, 0u, 2u, 1u, 4u};  // Slot 3 chartreuse-lime accent for Civic
        } else if (fluxo_any_trio_shot) {
            cap_hi.player_color_slots = {0u, 3u, 5u, 1u, 2u, 4u};  // Hydro Cyan, Bio Green, Pyro Flame
        } else if (fluxo_props_shot || fluxo_slot) {
            cap_hi.player_color_slots = {0u, 2u, 3u, 5u, 1u, 4u};  // Slot 0 cyan/azure, Slot 2 magenta Zephyr
        } else {
            cap_hi.player_color_slots = {1u, 5u, 0u, 2u, 1u, 4u};  // Amber, Coral, Cyan, Magenta, Gold/Amber, Violet
        }

        CameraConfig cap_cam_cfg{};
        cap_cam_cfg.orbit_mode = true;
        cap_cam_cfg.orbit_target = Vec3f{0.0f, 1.05f, 0.0f};
        cap_cam_cfg.orbit_pitch_rad = 0.09f;
        if (civic_scale_shot) {
            cap_cam_cfg.orbit_target = Vec3f{0.0f, 1.00f, 0.0f};
            cap_cam_cfg.orbit_yaw_rad = 0.24f;
            cap_cam_cfg.orbit_pitch_rad = 0.06f;
            cap_cam_cfg.orbit_distance = 10.6f;
        } else if (civic_props_a_shot) {
            cap_cam_cfg.orbit_target = Vec3f{0.10f, 1.55f, 0.0f};
            cap_cam_cfg.orbit_yaw_rad = 0.22f;
            cap_cam_cfg.orbit_pitch_rad = 0.08f;
            cap_cam_cfg.orbit_distance = 11.8f;
        } else if (civic_props_b_shot) {
            cap_cam_cfg.orbit_target = Vec3f{0.10f, 1.48f, 0.0f};
            cap_cam_cfg.orbit_yaw_rad = 0.20f;
            cap_cam_cfg.orbit_pitch_rad = 0.08f;
            cap_cam_cfg.orbit_distance = 11.6f;
        } else if (fluxo_trio_shot) {
            cap_cam_cfg.orbit_target = Vec3f{0.05f, 1.05f, 0.0f};
            cap_cam_cfg.orbit_yaw_rad = 0.52f;
            cap_cam_cfg.orbit_pitch_rad = 0.06f;
            cap_cam_cfg.orbit_distance = 9.0f;
        } else if (fluxo_trio_front_shot) {
            cap_cam_cfg.orbit_target = Vec3f{0.05f, 1.05f, 0.0f};
            cap_cam_cfg.orbit_yaw_rad = 0.88f;
            cap_cam_cfg.orbit_pitch_rad = 0.06f;
            cap_cam_cfg.orbit_distance = 9.6f;
        } else if (fluxo_trio_side_shot) {
            cap_cam_cfg.orbit_target = Vec3f{0.05f, 1.05f, 0.0f};
            cap_cam_cfg.orbit_yaw_rad = 0.0f;
            cap_cam_cfg.orbit_pitch_rad = 0.05f;
            cap_cam_cfg.orbit_distance = 10.2f;
        } else if (fluxo_props_shot) {
            cap_cam_cfg.orbit_target = Vec3f{-0.10f, 1.38f, 0.0f};
            cap_cam_cfg.orbit_yaw_rad = 0.42f;
            cap_cam_cfg.orbit_pitch_rad = 0.08f;
            cap_cam_cfg.orbit_distance = 11.2f;
        } else if (ledgehang_shot) {
            cap_cam_cfg.orbit_target = Vec3f{
                static_cast<float>(cap_arena.ledges[0].grab_pos.x.raw) / 65536.0f - 0.35f,
                static_cast<float>(cap_arena.ledges[0].grab_pos.y.raw) / 65536.0f - 0.65f,
                0.0f,
            };
            cap_cam_cfg.orbit_yaw_rad = -0.18f;
            cap_cam_cfg.orbit_pitch_rad = 0.06f;
            cap_cam_cfg.orbit_distance = 5.6f;
        } else if (holster_shot) {
            cap_cam_cfg.orbit_target = Vec3f{0.0f, 0.92f, 0.0f};
            cap_cam_cfg.orbit_yaw_rad = 0.36f;
            cap_cam_cfg.orbit_pitch_rad = 0.08f;
            cap_cam_cfg.orbit_distance = 8.4f;
        } else if (capture_angle == "side") {
            cap_cam_cfg.orbit_yaw_rad = 0.0f;
            cap_cam_cfg.orbit_distance = single_slot ? 4.2f : 14.5f;
        } else if (capture_angle == "front") {
            cap_cam_cfg.orbit_yaw_rad = single_slot ? 1.50f : 0.72f;
            cap_cam_cfg.orbit_distance = single_slot ? 4.2f : 13.6f;
        } else {
            // "threequarter" default heroic 3/4 view showing faces, visors, lapels, horns, pauldrons & tails
            cap_cam_cfg.orbit_yaw_rad = single_slot ? 0.62f : 0.42f;
            cap_cam_cfg.orbit_distance = single_slot ? 4.2f : 15.2f;
        }

        ArenaCamera cap_cam{};
        cap_cam.set_config(cap_cam_cfg);
        cap_cam.update(cap_state, cap_rules.stage(StageId::Arena), 0.0f);

        int vp_w = 1280;
        int vp_h = 720;
        SDL_GetWindowSizeInPixels(window, &vp_w, &vp_h);
        if (vp_w <= 0 || vp_h <= 0) {
            vp_w = 1280;
            vp_h = 720;
        }

        RenderOverlays no_ov{};
        for (int rf = 0; rf < 2; ++rf) {
            renderer.render(
                cap_state, cap_rules, cap_cam, vp_w, vp_h, no_ov,
                static_cast<uint32_t>(rf + 1), cap_hi, nullptr, 0.5f);
            SDL_GL_SwapWindow(window);
        }
        // Re-render final frame into backbuffer and read back BEFORE swap so GL_BACK pixels are guaranteed valid
        renderer.render(
            cap_state, cap_rules, cap_cam, vp_w, vp_h, no_ov,
            3u, cap_hi, nullptr, 0.5f);
        glFinish();

        std::vector<uint8_t> raw_pixels(static_cast<std::size_t>(vp_w) * static_cast<std::size_t>(vp_h) * 4u);
        glPixelStorei(GL_PACK_ALIGNMENT, 1);
        glReadBuffer(GL_BACK);
        glReadPixels(0, 0, vp_w, vp_h, GL_RGBA, GL_UNSIGNED_BYTE, raw_pixels.data());
        const GLenum gl_err = glGetError();

        SDL_Surface* surf = SDL_CreateSurface(vp_w, vp_h, SDL_PIXELFORMAT_RGBA32);
        bool saved_ok = false;
        if (surf != nullptr) {
            const std::size_t row_bytes = static_cast<std::size_t>(vp_w) * 4u;
            uint8_t* dst_base = static_cast<uint8_t*>(surf->pixels);
            for (int y = 0; y < vp_h; ++y) {
                const uint8_t* src_row = raw_pixels.data() + static_cast<std::size_t>(vp_h - 1 - y) * row_bytes;
                uint8_t* dst_row = dst_base + static_cast<std::size_t>(y) * static_cast<std::size_t>(surf->pitch);
                std::memcpy(dst_row, src_row, row_bytes);
            }
            saved_ok = SDL_SaveBMP(surf, capture_roster_path.c_str());
            SDL_DestroySurface(surf);
        }

        std::printf(
            "[capture] saved=%s w=%d h=%d ok=%d gl_err=%u\n",
            capture_roster_path.c_str(), vp_w, vp_h, saved_ok ? 1 : 0, static_cast<unsigned>(gl_err));
        std::fflush(stdout);

        renderer.shutdown();
        ImGui_ImplOpenGL3_Shutdown();
        ImGui_ImplSDL3_Shutdown();
        ImGui::DestroyContext();
        SDL_GL_DestroyContext(gl_ctx);
        SDL_DestroyWindow(window);
        SDL_Quit();
        return (saved_ok && gl_err == GL_NO_ERROR) ? 0 : 1;
    }

    ControlsSaveDebouncer controls_save_debouncer{0.25f};
    ControlsSaveDebouncer audio_save_debouncer{0.25f};
    ControlsSaveDebouncer display_save_debouncer{0.25f};

    InputDriver input{};
    input.init();
    if (smoke_test_frames == 0) {
        ui.user_config_dir = user_paths.config_dir;
        DisplayConfig loaded_display = DisplayConfig::defaults();
        (void)load_display_config_file(user_paths.display_json, loaded_display);
        ui.display_config = loaded_display;
        apply_window_display_mode(window, ui.display_config.mode);

        ControlsConfig loaded_controls = ControlsConfig::defaults();
        if (load_controls_file(user_paths.controls_json, loaded_controls)) {
            input.set_controls(loaded_controls);
        }
        OnlineConfig loaded_online = OnlineConfig::defaults();
        if (load_online_config_file(user_paths.online_json, loaded_online)) {
            ui.online.config = loaded_online;
        }
        if (!cli_server_override.empty()) {
            ui.online.config.server_address = cli_server_override;
        }
        if (!cli_name_override.empty()) {
            ui.online.config.player_name = cli_name_override;
        }
        sanitize_online_config(ui.online.config);

        const std::string manifest_url =
            !cli_manifest_url_override.empty()
                ? cli_manifest_url_override
                : std::string(default_update_manifest_url());
        ui.updater.configure(
            manifest_url,
            user_paths.updates_dir,
            EDGECASE_ENABLE_STUDIO != 0,
            self_exe_path);
        if (!no_update_check && !manifest_url.empty()) {
            ui.updater.start_check(false);
        }
    }

    FeelAudio audio{};
    MatchAudioDirector audio_director{};
    if (smoke_test_frames == 0) {
        AudioSettings loaded_audio = AudioSettings::defaults();
        if (load_audio_config_file(user_paths.audio_json, loaded_audio)) {
            ui.audio_settings = loaded_audio;
        }
        sanitize_audio_settings(ui.audio_settings);
        audio.set_settings(ui.audio_settings);

        ui.music_bank = MusicBank::defaults();
        autoload_music_bank("data/music", ui.music_bank);
        audio.set_music_bank(ui.music_bank);
        (void)audio.init();
    }

    SessionController session{};
    ArenaCamera camera{};
    VfxSystem vfx{};

    if (smoke_test_frames == 0) {
        auto startup_rules = std::make_unique<SimRules>(session.rules());
        auto startup_bank = std::make_unique<AnimBank>();
        autoload_custom_content("data", *startup_rules, ui.content_meta, startup_bank.get());
        session.set_anim_bank(*startup_bank);
        session.set_rules(*startup_rules);
        session.reset_match(session.mode(), session.player_count(), session.starting_stocks());

        // Interactive boot lands cleanly on the live-arena Cyber-Arcade Title Screen
        ui.frontend.screen = FrontEndScreen::Title;
        ui.frontend.pause_menu_open = false;
        ui.frontend.show_perf_telemetry = false;
        ui.frontend.show_server_editor = !cli_server_override.empty();
        ui.show_lab_drawer = false;
        sync_local_presentation_colors(session, ui);
    }

    if (smoke_test_frames > 0) {
        ui.frontend.screen = FrontEndScreen::InMatch;
        ui.frontend.pause_menu_open = false;
        ui.frontend.show_perf_telemetry = true;
        ui.show_lab_drawer = true;
        ui.overlays.show_hitboxes = true;
        ui.overlays.show_hurtboxes = true;
        ui.overlays.show_bones = true;
        ui.overlays.show_ecb_and_ledge = true;
        ui.overlays.show_velocity_vectors = true;
        ui.overlays.show_blast_zones = true;
        ui.dummy_cfg.behavior = DummyBehavior::JabSpam;
        ui.rollback_cfg.enabled = true;
        ui.rollback_cfg.ping_rtt_ms = 80u;
        ui.rollback_cfg.jitter_ms = 10u;
        session.set_rollback_config(ui.rollback_cfg);
    }

    const double perf_freq = static_cast<double>(SDL_GetPerformanceFrequency());
    uint64_t prev_counter = SDL_GetPerformanceCounter();
    double sim_accum = 0.0;
    constexpr double kFixedDt = 1.0 / 60.0;
    GameState prev_render_state = session.state();

    float smooth_fps = 60.0f;
    double anim_time_accum = 0.0;
    uint32_t render_tick = 0u;
    int rendered_frames = 0;
    bool running = true;
    bool user_requested_quit = false;
    bool had_gl_error = false;
    bool prev_in_preview = session.is_move_preview_active();
    uint8_t prev_stage_id = session.state().stage.stage_id;
    SessionMode prev_session_mode = session.mode();
    uint32_t prev_vfx_sim_frame = session.state().frame;
    uint8_t prev_countdown_frames = session.state().stage.countdown_frames;
    bool prev_rumble_blocked = true;
    bool prev_suppress_local_inputs = true;
    bool prev_frame_popup_open = false;
    bool prev_potg_active = false;
    bool potg_nav_release_guard = false;
    uint8_t potg_swallowed_key_mask = 0u;
    auto potg_skip_scancode_bit = [](SDL_Scancode sc) noexcept -> uint8_t {
        switch (sc) {
            case SDL_SCANCODE_SPACE:    return static_cast<uint8_t>(1u << 0);
            case SDL_SCANCODE_RETURN:   return static_cast<uint8_t>(1u << 1);
            case SDL_SCANCODE_KP_ENTER: return static_cast<uint8_t>(1u << 2);
            case SDL_SCANCODE_ESCAPE:   return static_cast<uint8_t>(1u << 3);
            default:                    return 0u;
        }
    };

    auto drain_online_potg_frames = [&]() {
        const uint32_t synced_f = session.latest_online_confirmed_frame();
        if (synced_f == 0u || synced_f <= ui.potg_last_online_frame) {
            return;
        }
        const uint32_t kBuf = static_cast<uint32_t>(edgecase::net::kSnapshotBufferSize);
        const uint32_t min_f = (synced_f + 1u > kBuf) ? (synced_f + 1u - kBuf) : 1u;
        const uint32_t start_f = std::max(ui.potg_last_online_frame + 1u, min_f);
        for (uint32_t f = start_f; f <= synced_f; ++f) {
            const GameState* st = session.online_confirmed_state(f);
            if (st == nullptr) {
                continue;
            }
            if (!ui.potg_has_prev_online_state) {
                ui.potg_prev_online_state = *st;
                ui.potg_has_prev_online_state = true;
            } else {
                ui.potg_recorder.observe_frame(ui.potg_prev_online_state, *st, session.rules());
                ui.potg_prev_online_state = *st;
            }
            ui.potg_last_online_frame = f;
        }
    };

    auto start_potg_playback = [&]() {
        ui.frontend.pause_menu_open = false;
        ui.frontend.local_sim_paused = false;
        ui.frontend.online_match_menu_open = false;
        session.set_paused(false);
        vfx.clear();
        camera.clear_shake();
        camera.clear_lethal_zoom();
        ui.callout_splash.clear();
        input.stop_all_rumble();
        ui.potg_player.start(ui.potg_recorder);
        input.reset_potg_skip_latches();
    };

    while (running) {
        const uint64_t now = SDL_GetPerformanceCounter();
        double frame_dt = static_cast<double>(now - prev_counter) / perf_freq;
        prev_counter = now;
        if (frame_dt < 0.0) {
            frame_dt = 0.0;
        } else if (frame_dt > 0.1) {
            frame_dt = 0.1;
        }
        if (frame_dt > 1e-5) {
            const float inst_fps = static_cast<float>(1.0 / frame_dt);
            smooth_fps = smooth_fps * 0.9f + inst_fps * 0.1f;
        }

        bool req_step_fwd = false;
        bool req_step_back = false;

        SDL_Event ev{};
        while (SDL_PollEvent(&ev)) {
            const bool was_rebinding_or_claiming =
                input.is_rebinding() || input.is_claiming_controller();
            const bool non_pausing_start_filter =
                (ui.frontend.screen == FrontEndScreen::InMatch) &&
                ui.frontend.pause_menu_open &&
                !ui.frontend.local_sim_paused &&
                !ui.online.modal_open &&
                !(was_rebinding_or_claiming);
            const bool local_setup_p1_only =
                (ui.frontend.screen == FrontEndScreen::LocalSetup) &&
                !ui.online.modal_open &&
                !was_rebinding_or_claiming;
            const bool forward_to_imgui =
                should_forward_event_to_imgui_during_non_pausing_start(
                    ev,
                    input,
                    non_pausing_start_filter,
                    static_cast<std::size_t>(ui.frontend.start_menu_owner_slot),
                    ImGui::GetIO().WantTextInput) &&
                should_forward_event_to_imgui_during_local_setup(
                    ev,
                    input,
                    local_setup_p1_only,
                    ImGui::GetIO().WantTextInput);
            if (ev.type == SDL_EVENT_WINDOW_FOCUS_LOST) {
                potg_swallowed_key_mask = 0u;
            } else if (ev.type == SDL_EVENT_KEY_UP) {
                const uint8_t bit = potg_skip_scancode_bit(ev.key.scancode);
                if (bit != 0u && (potg_swallowed_key_mask & bit) != 0u) {
                    potg_swallowed_key_mask = static_cast<uint8_t>(
                        potg_swallowed_key_mask & static_cast<uint8_t>(~bit));
                    continue;
                }
            } else if (ev.type == SDL_EVENT_KEY_DOWN) {
                const uint8_t bit = potg_skip_scancode_bit(ev.key.scancode);
                if (bit != 0u) {
                    if ((potg_swallowed_key_mask & bit) != 0u) {
                        continue;
                    }
                    if (ui.potg_player.is_active() && !ImGui::GetIO().WantTextInput) {
                        if (!ev.key.repeat) {
                            potg_swallowed_key_mask = static_cast<uint8_t>(potg_swallowed_key_mask | bit);
                            ui.potg_player.skip();
                        }
                        continue;
                    }
                }
            }
            if (forward_to_imgui) {
                ImGui_ImplSDL3_ProcessEvent(&ev);
            }
            input.handle_event(ev);

            if (ev.type == SDL_EVENT_QUIT) {
                user_requested_quit = true;
                running = false;
            } else if (ev.type == SDL_EVENT_WINDOW_DISPLAY_CHANGED ||
                       ev.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED ||
                       ev.type == SDL_EVENT_WINDOW_RESIZED) {
                int fb_w = 0;
                int fb_h = 0;
                int win_w = 0;
                int win_h = 0;
                SDL_GetWindowSizeInPixels(window, &fb_w, &fb_h);
                SDL_GetWindowSize(window, &win_w, &win_h);
                if (fb_w > 0 && fb_h > 0) {
                    ui.ui_viewport = compute_presentation_viewport(fb_w, fb_h);
                }
                ImGuiIO& d_io = ImGui::GetIO();
                if (win_w > 0 && win_h > 0 && fb_w > 0 && fb_h > 0) {
                    d_io.DisplayFramebufferScale = ImVec2(
                        static_cast<float>(fb_w) / static_cast<float>(win_w),
                        static_cast<float>(fb_h) / static_cast<float>(win_h));
                } else {
                    const float disp_scale = SDL_GetWindowDisplayScale(window);
                    if (disp_scale > 0.0f && std::isfinite(disp_scale)) {
                        d_io.DisplayFramebufferScale = ImVec2(disp_scale, disp_scale);
                    }
                }
            } else if (ev.type == SDL_EVENT_KEY_DOWN && !ev.key.repeat) {
                if (smoke_test_frames == 0 &&
                    (ev.key.mod & SDL_KMOD_ALT) != 0 &&
                    (ev.key.scancode == SDL_SCANCODE_RETURN || ev.key.scancode == SDL_SCANCODE_KP_ENTER)) {
                    (void)toggle_display_mode_alt_enter(ui.display_config);
                    apply_window_display_mode(window, ui.display_config.mode);
                    ui.display_config_dirty = true;
                    continue;
                }
                const bool typing = ImGui::GetIO().WantTextInput;
                if (!typing && !was_rebinding_or_claiming &&
                    !input.is_rebinding() && !input.is_claiming_controller()) {
                    const bool in_online_match = (session.mode() == SessionMode::OnlineMatch);
                    const bool in_match_screen = (ui.frontend.screen == FrontEndScreen::InMatch);
                    switch (ev.key.scancode) {
                        case SDL_SCANCODE_F1:
                            if (!ui.potg_player.is_active() && can_toggle_lab_drawer(ui.frontend, ui.online.modal_open)) {
                                ui.show_lab_drawer = !ui.show_lab_drawer;
                            }
                            break;
                        case SDL_SCANCODE_ESCAPE:
                            if (ui.frontend.screen == FrontEndScreen::Settings) {
                                close_settings(ui.frontend);
                            } else if (ui.frontend.screen == FrontEndScreen::LocalSetup) {
                                if (ui.show_setup_move_list) {
                                    ui.show_setup_move_list = false;
                                } else {
                                    ui.frontend.screen = FrontEndScreen::Title;
                                }
                            } else if (ui.frontend.screen == FrontEndScreen::Online || ui.online.modal_open) {
                                if (ui.online.modal_open && ui.online.show_lobby_move_list) {
                                    ui.online.show_lobby_move_list = false;
                                } else {
                                    const OnlineEscapeAction act = evaluate_online_escape(ui.online.client.state());
                                    if (act == OnlineEscapeAction::CloseToTitleWipePassword) {
                                        wipe_all_online_passwords(ui.online);
                                        leave_online_screen(ui.frontend, ui.online.modal_open);
                                    } else if (act == OnlineEscapeAction::DisconnectAndCloseToTitle) {
                                        wipe_all_online_passwords(ui.online);
                                        ui.online.client.disconnect();
                                        leave_online_screen(ui.frontend, ui.online.modal_open);
                                    } else if (act == OnlineEscapeAction::CloseToTitleKeepConnection) {
                                        wipe_all_online_passwords(ui.online);
                                        leave_online_screen(ui.frontend, ui.online.modal_open);
                                    }
                                }
                            } else if (in_match_screen) {
                                const bool results_visible =
                                    session.match_result().match_over &&
                                    (in_online_match || !session.match_result().dismissed);
                                if (in_online_match) {
                                    const bool was_open = ui.frontend.online_match_menu_open;
                                    if (toggle_online_match_menu(
                                            ui.frontend, ui.show_lab_drawer, session.mode(), results_visible) &&
                                        !was_open && ui.frontend.online_match_menu_open) {
                                        ui.frontend.start_menu_owner_slot = session.local_online_slot();
                                        ui.frontend.start_menu_tab = 0;
                                        input.swallow_all_held_gamepad_buttons();
                                    }
                                } else if (session.is_move_preview_active()) {
                                    exit_move_preview(session, ui);
                                    prev_render_state = session.state();
                                    sim_accum = 0.0;
                                } else if (ui.show_lab_drawer) {
                                    ui.show_lab_drawer = false;
                                } else if (can_toggle_local_pause_menu(ui.frontend.screen, session.mode(), results_visible)) {
                                    if (!ui.frontend.pause_menu_open) {
                                        uint8_t kb_owner = 0u;
                                        for (std::size_t s = 0u; s < kMaxPlayers; ++s) {
                                            if (input.slots()[s].kind == InputSourceKind::KeyboardP1) {
                                                kb_owner = static_cast<uint8_t>(s);
                                                break;
                                            }
                                        }
                                        ui.frontend.pause_menu_open = true;
                                        ui.frontend.start_menu_owner_slot = kb_owner;
                                        ui.frontend.start_menu_tab = 0;
                                        ui.frontend.local_sim_paused = false;
                                        session.set_paused(false);
                                    } else {
                                        const bool was_local_paused = ui.frontend.local_sim_paused;
                                        const uint8_t prev_owner = ui.frontend.start_menu_owner_slot;
                                        ui.frontend.pause_menu_open = false;
                                        ui.frontend.local_sim_paused = false;
                                        session.set_paused(false);
                                        if (was_local_paused) {
                                            input.swallow_all_held_gamepad_buttons();
                                        } else {
                                            input.swallow_held_gamepad_buttons_for_player_slot(prev_owner);
                                        }
                                    }
                                }
                            }
                            break;
                        case SDL_SCANCODE_F2:
                            if (!ui.potg_player.is_active() && in_match_screen && !in_online_match && !ui.online.modal_open && !ui.frontend.pause_menu_open) {
                                if (session.is_move_preview_active()) {
                                    exit_move_preview(session, ui);
                                    prev_render_state = session.state();
                                    sim_accum = 0.0;
                                } else {
                                    session.set_paused(!session.is_paused());
                                }
                            }
                            break;
                        case SDL_SCANCODE_F3:
                            if (!ui.potg_player.is_active() && in_match_screen && !in_online_match && !ui.online.modal_open &&
                                !ui.frontend.pause_menu_open && !session.is_move_preview_active()) {
                                session.set_paused(true);
                                req_step_fwd = true;
                            }
                            break;
                        case SDL_SCANCODE_F4:
                            if (!ui.potg_player.is_active() && in_match_screen && !in_online_match && !ui.online.modal_open &&
                                !ui.frontend.pause_menu_open && !session.is_move_preview_active()) {
                                session.set_paused(true);
                                req_step_back = true;
                            }
                            break;
                        case SDL_SCANCODE_F5:
                            if (in_match_screen && !in_online_match && !ui.online.modal_open &&
                                !ui.frontend.pause_menu_open) {
                                exit_move_preview(session, ui);
                                reset_potg_for_new_match(ui);
                                session.reset_match(
                                    session.mode(), session.player_count(), session.starting_stocks());
                                prev_render_state = session.state();
                                sim_accum = 0.0;
                                vfx.clear();
                                ui.hud_impact.reset();
                                ui.callout_splash.clear();
                            }
                            break;
                        default:
                            break;
                    }
                }
            }
        }

        const uint8_t suppressed_mask =
            compute_suppressed_slot_mask(ui.frontend, ui.online.modal_open, session.mode());
        const bool suppress_all_local =
            (ui.frontend.screen != FrontEndScreen::InMatch) ||
            ui.online.modal_open ||
            ui.potg_player.is_active() ||
            (ui.frontend.pause_menu_open && ui.frontend.local_sim_paused) ||
            (session.mode() == SessionMode::OnlineMatch && ui.frontend.online_match_menu_open);
        if (prev_suppress_local_inputs && !suppress_all_local) {
            input.swallow_all_held_gamepad_buttons();
        }
        prev_suppress_local_inputs = suppress_all_local;
        const bool suppress_kb =
            ImGui::GetIO().WantTextInput ||
            suppress_all_local;
        FrameInputs live_inputs = input.poll_frame_inputs(suppress_kb, suppressed_mask);
        if (suppress_all_local) {
            live_inputs = FrameInputs{};
        }
        const bool results_visible_start =
            session.match_result().match_over &&
            (session.mode() == SessionMode::OnlineMatch || !session.match_result().dismissed);
        int cancel_player_slot = -1;
        int cancel_gp_slot = -1;
        int start_player_slot = -1;
        int start_gp_slot = -1;
        if (ui.potg_player.is_active()) {
            (void)input.consume_gamepad_cancel_pressed_owner(cancel_player_slot, cancel_gp_slot);
            (void)input.consume_start_pressed_owner(start_player_slot, start_gp_slot);
            if (input.consume_potg_skip_pressed()) {
                ui.potg_player.skip();
            }
        } else {
        if (input.consume_gamepad_cancel_pressed_owner(cancel_player_slot, cancel_gp_slot)) {
            const GamepadCancelAction cact = evaluate_gamepad_cancel_action(
                ui.frontend,
                ui.online.modal_open,
                ImGui::GetIO().WantTextInput,
                input.is_rebinding() || input.is_claiming_controller(),
                prev_frame_popup_open);
            switch (cact) {
                case GamepadCancelAction::CloseSettings:
                    close_settings(ui.frontend);
                    input.swallow_all_held_gamepad_buttons();
                    if (ui.frontend.screen == FrontEndScreen::LocalSetup) {
                        input.reset_couch_lobby_latches();
                    }
                    break;
                case GamepadCancelAction::BackToTitle:
                    // Handled per-pad inside LocalSetup via apply_couch_lobby_actions() so
                    // P2..P6 pressing B only unlocks READY! and P1 closes Move List first.
                    break;
                case GamepadCancelAction::ClosePause:
                    if (ui.frontend.local_sim_paused ||
                        cancel_player_slot == static_cast<int>(ui.frontend.start_menu_owner_slot)) {
                        const bool was_local_paused = ui.frontend.local_sim_paused;
                        const uint8_t prev_owner = ui.frontend.start_menu_owner_slot;
                        ui.frontend.pause_menu_open = false;
                        ui.frontend.local_sim_paused = false;
                        session.set_paused(false);
                        if (was_local_paused) {
                            input.swallow_all_held_gamepad_buttons();
                        } else if (cancel_gp_slot >= 0) {
                            input.swallow_held_gamepad_buttons_for_gp_slot(cancel_gp_slot);
                        } else {
                            input.swallow_held_gamepad_buttons_for_player_slot(prev_owner);
                        }
                    }
                    break;
                case GamepadCancelAction::CloseOnlineMatchMenu:
                    ui.frontend.online_match_menu_open = false;
                    ui.frontend.show_controls_cheatsheet = false;
                    input.swallow_all_held_gamepad_buttons();
                    break;
                case GamepadCancelAction::OnlineEscape: {
                    const OnlineEscapeAction act = evaluate_online_escape(ui.online.client.state());
                    if (act == OnlineEscapeAction::CloseToTitleWipePassword) {
                        wipe_all_online_passwords(ui.online);
                        leave_online_screen(ui.frontend, ui.online.modal_open);
                    } else if (act == OnlineEscapeAction::DisconnectAndCloseToTitle) {
                        wipe_all_online_passwords(ui.online);
                        ui.online.client.disconnect();
                        leave_online_screen(ui.frontend, ui.online.modal_open);
                    } else if (act == OnlineEscapeAction::CloseToTitleKeepConnection) {
                        wipe_all_online_passwords(ui.online);
                        leave_online_screen(ui.frontend, ui.online.modal_open);
                    }
                    break;
                }
                case GamepadCancelAction::None:
                default:
                    break;
            }
        }
        if (input.consume_start_pressed_owner(start_player_slot, start_gp_slot) &&
            ui.frontend.screen == FrontEndScreen::InMatch &&
            !ui.online.modal_open &&
            !results_visible_start) {
            (void)start_gp_slot;
            if (session.mode() == SessionMode::OnlineMatch) {
                const bool was_open = ui.frontend.online_match_menu_open;
                if (toggle_online_match_menu(
                        ui.frontend, ui.show_lab_drawer, session.mode(), results_visible_start)) {
                    if (!was_open && ui.frontend.online_match_menu_open) {
                        ui.frontend.start_menu_owner_slot = session.local_online_slot();
                        ui.frontend.start_menu_tab = 0;
                    }
                    input.swallow_all_held_gamepad_buttons();
                }
            } else if (session.is_move_preview_active()) {
                exit_move_preview(session, ui);
                prev_render_state = session.state();
                sim_accum = 0.0;
            } else if (ui.show_lab_drawer) {
                session.set_paused(!session.is_paused());
            } else if (can_toggle_local_pause_menu(ui.frontend.screen, session.mode(), results_visible_start)) {
                const uint8_t resolved_owner =
                    (start_player_slot >= 0 && static_cast<std::size_t>(start_player_slot) < kMaxPlayers)
                        ? static_cast<uint8_t>(start_player_slot)
                        : 0u;
                if (!ui.frontend.pause_menu_open) {
                    ui.frontend.pause_menu_open = true;
                    ui.frontend.start_menu_owner_slot = resolved_owner;
                    ui.frontend.start_menu_tab = 0;
                    ui.frontend.local_sim_paused = false;
                    session.set_paused(false);
                    if (start_gp_slot >= 0) {
                        input.swallow_held_gamepad_buttons_for_gp_slot(start_gp_slot);
                    } else {
                        input.swallow_held_gamepad_buttons_for_player_slot(resolved_owner);
                    }
                } else if (ui.frontend.start_menu_owner_slot == resolved_owner) {
                    const bool was_local_paused = ui.frontend.local_sim_paused;
                    ui.frontend.pause_menu_open = false;
                    ui.frontend.local_sim_paused = false;
                    session.set_paused(false);
                    if (was_local_paused) {
                        input.swallow_all_held_gamepad_buttons();
                    } else if (start_gp_slot >= 0) {
                        input.swallow_held_gamepad_buttons_for_gp_slot(start_gp_slot);
                    } else {
                        input.swallow_held_gamepad_buttons_for_player_slot(resolved_owner);
                    }
                }
            }
        }
        }

        if (smoke_test_frames == 0) {
            sync_online_client_and_session(session, input, ui, edgecase::net::steady_now_ms());
            if (ui.potg_player.is_active() &&
                should_abort_online_potg(session.mode(), ui.online.client.state())) {
                ui.potg_player.stop();
            }
            const bool results_now =
                session.match_result().match_over &&
                (session.mode() == SessionMode::OnlineMatch || !session.match_result().dismissed);
            const bool peer_dc = (ui.online.client.state() == edgecase::net::OnlineClientState::Disconnected);
            if (ui.frontend.online_match_menu_open &&
                should_auto_close_online_match_menu(session.mode(), results_now, peer_dc)) {
                ui.frontend.online_match_menu_open = false;
                ui.frontend.show_controls_cheatsheet = false;
            }

            const char* scr_name = "InMatch";
            switch (ui.frontend.screen) {
                case FrontEndScreen::Title: scr_name = "Title"; break;
                case FrontEndScreen::LocalSetup: scr_name = "LocalSetup"; break;
                case FrontEndScreen::Online: scr_name = "Online"; break;
                case FrontEndScreen::Settings: scr_name = "Settings"; break;
                case FrontEndScreen::InMatch: scr_name = "InMatch"; break;
            }
            const char* mode_name = "TrainingLab";
            switch (session.mode()) {
                case SessionMode::TrainingLab: mode_name = "TrainingLab"; break;
                case SessionMode::LocalVersus: mode_name = "LocalVersus"; break;
                case SessionMode::OnlineMatch: mode_name = "OnlineMatch"; break;
            }
            update_crash_context(CrashContext{
                current_app_version().data(),
                current_platform_key().data(),
                scr_name,
                mode_name,
                session.state().stage.stage_id,
                session.state().frame,
            });
        }

        if (smoke_test_frames > 0) {
            // Deterministic smoke test driving combat, overlays, and rollback stress on real GPU
            live_inputs = FrameInputs{};
            live_inputs.players[0].stick_x = ((rendered_frames % 20) < 12) ? static_cast<int8_t>(127)
                                                                           : static_cast<int8_t>(-127);
            if ((rendered_frames % 10) == 0) {
                live_inputs.players[0].buttons = InputButton::Attack;
            }
            if ((rendered_frames % 18) == 0) {
                live_inputs.players[0].buttons =
                    static_cast<uint16_t>(live_inputs.players[0].buttons | InputButton::Jump);
            }
            if (rendered_frames == 25) {
                session.trigger_rollback_spike(6u);
            }
            prev_render_state = session.state();
            session.advance_live_tick(live_inputs, ui.dummy_cfg, 1u);
            audio.on_state_step(prev_render_state, session.state(), session.rules());
            vfx.on_state_step(prev_render_state, session.state(), session.rules(), ui.highlights.player_color_slots);
            vfx.tick(static_cast<float>(kFixedDt));
        } else if (session.mode() == SessionMode::OnlineMatch) {
            // Sub-frame UDP polling + symmetric rollback clock-drift pacing
            session.poll_online_network();
            if (!ui.potg_player.is_active()) {
                const int32_t adv = session.online_frame_advantage();
                double paced_dt = kFixedDt;
                if (adv >= 4) {
                    paced_dt = kFixedDt * 1.25;
                } else if (adv >= 2) {
                    paced_dt = kFixedDt * 1.08;
                }
                sim_accum += frame_dt;
                int ticks = 0;
                while (sim_accum >= paced_dt && ticks < 4) {
                    prev_render_state = session.state();
                    const auto step_res = session.advance_online_tick(live_inputs.players[0]);
                    ui.online.waiting_for_peers = (step_res == edgecase::net::StepStatus::WaitingForPeers);
                    if (step_res == edgecase::net::StepStatus::Advanced) {
                        audio.on_state_step(prev_render_state, session.state(), session.rules());
                        vfx.on_state_step(
                            prev_render_state, session.state(), session.rules(), ui.highlights.player_color_slots);
                        if (ui.frontend.screen == FrontEndScreen::InMatch && !session.is_move_preview_active()) {
                            if (ui.vfx_enabled) {
                                const CameraShakeImpulse shk = compute_combat_camera_shake(
                                    prev_render_state, session.state(), session.rules());
                                if (shk.trauma > 0.0f) {
                                    camera.add_shake(shk.trauma, shk.dir_x, shk.dir_y);
                                }
                                const LethalZoomImpulse lzi = compute_lethal_hit_impulse(
                                    prev_render_state, session.state(), session.rules());
                                if (lzi.triggered) {
                                    camera.trigger_lethal_zoom(lzi.focus_point, lzi.strength);
                                }
                            }
                            const RumbleFrameEvents rmb = compute_rumble_pulses(
                                prev_render_state, session.state(), session.rules(),
                                session.mode(), session.local_online_slot(),
                                input.controls().rumble_enabled);
                            input.apply_rumble_events(rmb, session.mode(), session.local_online_slot());
                        }
                    }
                    drain_online_potg_frames();
                    sim_accum -= paced_dt;
                    ++ticks;
                }
                if (ticks == 4 && sim_accum > paced_dt) {
                    sim_accum = 0.0;
                }
            }
        } else {
            if (!session.is_paused() && !session.is_move_preview_active() && !ui.potg_player.is_active()) {
                const bool attract_backdrop = (ui.frontend.screen != FrontEndScreen::InMatch);
                DummyConfig calm_dummy{};
                calm_dummy.behavior = DummyBehavior::Stand;
                const DummyConfig& active_dummy_cfg = attract_backdrop ? calm_dummy : ui.dummy_cfg;

                sim_accum += frame_dt;
                int ticks = 0;
                while (sim_accum >= kFixedDt && ticks < 4) {
                    prev_render_state = session.state();
                    const bool was_match_over = session.match_result().match_over;
                    session.advance_live_tick(live_inputs, active_dummy_cfg, 1u, attract_backdrop);
                    if (!attract_backdrop) {
                        if (session.mode() == SessionMode::LocalVersus && !was_match_over) {
                            ui.potg_recorder.observe_frame(prev_render_state, session.state(), session.rules());
                        }
                        audio.on_state_step(prev_render_state, session.state(), session.rules());
                        vfx.on_state_step(
                            prev_render_state, session.state(), session.rules(), ui.highlights.player_color_slots);
                        if (ui.vfx_enabled) {
                            const CameraShakeImpulse shk = compute_combat_camera_shake(
                                prev_render_state, session.state(), session.rules());
                            if (shk.trauma > 0.0f) {
                                camera.add_shake(shk.trauma, shk.dir_x, shk.dir_y);
                            }
                            const LethalZoomImpulse lzi = compute_lethal_hit_impulse(
                                prev_render_state, session.state(), session.rules());
                            if (lzi.triggered) {
                                camera.trigger_lethal_zoom(lzi.focus_point, lzi.strength);
                            }
                        }
                        const RumbleFrameEvents rmb = compute_rumble_pulses(
                            prev_render_state, session.state(), session.rules(),
                            session.mode(), session.local_online_slot(),
                            input.controls().rumble_enabled);
                        input.apply_rumble_events(rmb, session.mode(), session.local_online_slot());
                    }
                    sim_accum -= kFixedDt;
                    ++ticks;
                }
                if (ticks == 4 && sim_accum > kFixedDt) {
                    sim_accum = 0.0;
                }
            } else {
                prev_render_state = session.state();
                sim_accum = 0.0;
            }
        }

        // Advance Animation Studio timeline playback before drawing UI
#if EDGECASE_ENABLE_STUDIO
        if (smoke_test_frames == 0 && ui.anim_editor.active) {
            tick_anim_studio_playback(session, ui, static_cast<float>(frame_dt));
        }
#endif

        // Submit online MatchEndReq immediately on the frame match_over flips true so POTG auto-starts
        // on the same frame without flashing Online Match Results or enabling nav for 1 frame.
        if (smoke_test_frames == 0 &&
            session.mode() == SessionMode::OnlineMatch &&
            session.match_result().match_over &&
            !ui.online.match_end_reported) {
            drain_online_potg_frames();
            sync_online_client_and_session(session, input, ui, edgecase::net::steady_now_ms());
            if (ui.potg_player.is_active() &&
                should_abort_online_potg(session.mode(), ui.online.client.state())) {
                ui.potg_player.stop();
            }
            const bool results_now =
                session.match_result().match_over &&
                (session.mode() == SessionMode::OnlineMatch || !session.match_result().dismissed);
            const bool peer_dc = (ui.online.client.state() == edgecase::net::OnlineClientState::Disconnected);
            if (ui.frontend.online_match_menu_open &&
                should_auto_close_online_match_menu(session.mode(), results_now, peer_dc)) {
                ui.frontend.online_match_menu_open = false;
                ui.frontend.show_controls_cheatsheet = false;
            }
        }

        // Auto-trigger POTG once match ends (after online MatchEndReq submission) and handle manual REPLAY POTG
        if (smoke_test_frames == 0 &&
            ui.frontend.screen == FrontEndScreen::InMatch &&
            session.match_result().match_over &&
            !ui.potg_auto_played_for_match &&
            !should_abort_online_potg(session.mode(), ui.online.client.state()) &&
            (session.mode() == SessionMode::LocalVersus ||
             (session.mode() == SessionMode::OnlineMatch && ui.online.match_end_reported))) {
            ui.potg_auto_played_for_match = true;
            if (session.mode() == SessionMode::OnlineMatch) {
                drain_online_potg_frames();
            }
            ui.potg_recorder.finalize_at_match_end();
            if (ui.potg_recorder.has_highlight()) {
                start_potg_playback();
            }
        }
        if (ui.potg_replay_requested) {
            ui.potg_replay_requested = false;
            if (ui.potg_recorder.has_highlight() &&
                !should_abort_online_potg(session.mode(), ui.online.client.state())) {
                start_potg_playback();
            }
        }
        if (potg_nav_release_guard && !input.has_any_potg_skip_swallowed_button()) {
            potg_nav_release_guard = false;
        }

        // Start Dear ImGui frame and handle UI controls
        const uint32_t frame_before_ui = session.state().frame;
        const uint64_t chk_before_ui = checksum(session.state());
        const bool potg_block_nav = ui.potg_player.is_active() || prev_potg_active || potg_nav_release_guard;
        // Toggle Dear ImGui gamepad + keyboard nav strictly when menus/overlays/results are active
        {
            const bool results_vis_nav =
                session.match_result().match_over &&
                (session.mode() == SessionMode::OnlineMatch || !session.match_result().dismissed);
            const bool enable_nav = (smoke_test_frames == 0) && should_enable_imgui_gamepad_nav(
                ui.frontend, ui.online.modal_open, results_vis_nav,
                input.is_rebinding() || input.is_claiming_controller(),
                potg_block_nav);
            const bool non_pausing_start_filter =
                (ui.frontend.screen == FrontEndScreen::InMatch) &&
                ui.frontend.pause_menu_open &&
                !ui.frontend.local_sim_paused &&
                !ui.online.modal_open &&
                !(input.is_rebinding() || input.is_claiming_controller());
            const bool local_setup_p1_only =
                (ui.frontend.screen == FrontEndScreen::LocalSetup) &&
                !ui.online.modal_open &&
                !(input.is_rebinding() || input.is_claiming_controller());
            const std::size_t owner_slot = static_cast<std::size_t>(ui.frontend.start_menu_owner_slot);
            const InputSourceKind owner_kind =
                (owner_slot < kMaxPlayers) ? input.slots()[owner_slot].kind : InputSourceKind::None;
            const NonPausingStartImGuiNavFlags nav_flags =
                resolve_non_pausing_start_imgui_nav_flags(non_pausing_start_filter, owner_kind);
            ImGuiIO& nav_cfg_io = ImGui::GetIO();
            if (enable_nav && nav_flags.enable_gamepad) {
                nav_cfg_io.ConfigFlags |= ImGuiConfigFlags_NavEnableGamepad;
            } else {
                nav_cfg_io.ConfigFlags &= ~ImGuiConfigFlags_NavEnableGamepad;
            }
            if (enable_nav && nav_flags.enable_keyboard) {
                nav_cfg_io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
            } else {
                nav_cfg_io.ConfigFlags &= ~ImGuiConfigFlags_NavEnableKeyboard;
            }
            // Drive ImGui SDL3 backend in Manual gamepad mode so ImGui_ImplSDL3_UpdateGamepads()
            // polls ONLY the Start menu owner during non-pausing local Start menus, and ONLY P1
            // during LocalSetup (so P2..P6 pick independently without moving ImGui's cursor).
            const bool single_owner_imgui_pads = non_pausing_start_filter || local_setup_p1_only;
            const std::size_t imgui_owner_slot = local_setup_p1_only ? 0u : owner_slot;
            std::array<SDL_Gamepad*, GamepadSlotTable::kMaxSlots> imgui_pads{};
            const int pad_count =
                (smoke_test_frames == 0)
                    ? input.collect_imgui_gamepad_handles(single_owner_imgui_pads, imgui_owner_slot, imgui_pads)
                    : 0;
            ImGui_ImplSDL3_SetGamepadMode(
                ImGui_ImplSDL3_GamepadMode_Manual,
                pad_count > 0 ? imgui_pads.data() : nullptr,
                pad_count);
        }
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplSDL3_NewFrame();
        ui::strip_imgui_nav_windowing_events(ImGui::GetCurrentContext());
        ImGui::NewFrame();

        {
            const ImGuiIO& nav_io = ImGui::GetIO();
            ui.ui_viewport = compute_presentation_viewport(
                static_cast<int>(std::lround(nav_io.DisplaySize.x)),
                static_cast<int>(std::lround(nav_io.DisplaySize.y)));
        }

        {
            const bool results_vis_focus =
                session.match_result().match_over &&
                (session.mode() == SessionMode::OnlineMatch || !session.match_result().dismissed) &&
                !potg_block_nav;
            ui.frontend.focus_tracker.update(
                ui.frontend.screen,
                ui.frontend.pause_menu_open,
                ui.frontend.online_match_menu_open,
                results_vis_focus,
                ui.show_setup_move_list,
                ui.online.show_lobby_move_list,
                ui.online.client.state() == edgecase::net::OnlineClientState::InBrowser);
        }

        if (draw_match_hud_and_lab_ui(
                session, input, audio, ui, smooth_fps, req_step_fwd, req_step_back)) {
            SDL_GL_SetSwapInterval(ui.vsync_enabled ? 1 : 0);
        }
        prev_frame_popup_open = ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId);

        // Clear stale VFX/HUD/splash transitions BEFORE audio_director triggers new match callouts (e.g. FIGHT!)
        const bool in_preview_pre = session.is_move_preview_active();
        const bool stage_changed_pre = (session.state().stage.stage_id != prev_stage_id);
        const bool mode_changed_pre = (session.mode() != prev_session_mode);
        const bool frame_rewound_pre = (session.state().frame < prev_vfx_sim_frame);
        if (should_clear_vfx_on_transition(
                in_preview_pre, prev_in_preview, req_step_back, stage_changed_pre, mode_changed_pre, frame_rewound_pre)) {
            vfx.clear();
            camera.clear_shake();
            camera.clear_lethal_zoom();
            input.stop_all_rumble();
            ui.hud_impact.reset();
        }
        if (should_clear_callout_splash_on_transition(
                session.mode(), in_preview_pre, prev_in_preview, req_step_back,
                stage_changed_pre, mode_changed_pre, frame_rewound_pre, false)) {
            ui.callout_splash.clear();
        }

        bool triggered_callout_this_frame = false;
        if (smoke_test_frames == 0) {
            if (input.consume_controls_dirty()) {
                controls_save_debouncer.mark_dirty();
            }
            if (controls_save_debouncer.tick(static_cast<float>(frame_dt))) {
                (void)save_controls_file(user_paths.controls_json, input.controls());
            }
            if (ui.online.config_dirty) {
                ui.online.config_dirty = false;
                (void)save_online_config_file(user_paths.online_json, ui.online.config);
            }
            if (ui.audio_settings_dirty) {
                ui.audio_settings_dirty = false;
                audio_save_debouncer.mark_dirty();
            }
            if (audio_save_debouncer.tick(static_cast<float>(frame_dt))) {
                (void)save_audio_config_file(user_paths.audio_json, ui.audio_settings);
            }
            if (ui.display_mode_apply_requested) {
                ui.display_mode_apply_requested = false;
                apply_window_display_mode(window, ui.display_config.mode);
            }
            if (ui.display_config_dirty) {
                ui.display_config_dirty = false;
                display_save_debouncer.mark_dirty();
            }
            if (display_save_debouncer.tick(static_cast<float>(frame_dt))) {
                (void)save_display_config_file(user_paths.display_json, ui.display_config);
            }
            {
                AudioDirectorContext dctx{};
                dctx.mode = session.mode();
                dctx.paused = session.is_paused();
                dctx.in_preview = session.is_move_preview_active();
                dctx.modal_open = is_frontend_blocking_gameplay(ui.frontend, ui.online.modal_open);
                dctx.match_over = session.match_result().match_over;
                dctx.starting_stocks = session.starting_stocks();
#if EDGECASE_ENABLE_STUDIO
                if (ui.music_editor.active && ui.frontend.screen == FrontEndScreen::InMatch) {
                    dctx.studio_music_override = true;
                    dctx.studio_track = ui.music_editor.selected_track;
                    dctx.studio_override_intensity = ui.music_editor.override_intensity;
                    dctx.studio_intensity = ui.music_editor.audition_intensity;
                }
#endif
                audio_director.update(session.latest_confirmed_state(), dctx, audio);
                if (audio_director.fired_announcer_this_update() &&
                    ui.frontend.screen == FrontEndScreen::InMatch &&
                    !ui.potg_player.is_active() &&
                    !(ui.frontend.pause_menu_open && ui.frontend.local_sim_paused)) {
                    ui.callout_splash.trigger(audio_director.last_announcer_fired());
                    triggered_callout_this_frame = true;
                }
            }
            const uint8_t cur_cd = session.state().stage.countdown_frames;
            if (ui.frontend.screen == FrontEndScreen::InMatch &&
                !session.is_move_preview_active() &&
                prev_countdown_frames > 0u &&
                cur_cd == 0u &&
                !(ui.frontend.pause_menu_open && ui.frontend.local_sim_paused)) {
                ui.callout_splash.trigger(AnnouncerCue::Fight);
                triggered_callout_this_frame = true;
            }
            prev_countdown_frames = cur_cd;
            if (ui.frontend.request_quit) {
                user_requested_quit = true;
                running = false;
            }
            if (should_apply_update_restart(
                    ui.request_update_restart,
                    user_requested_quit,
                    session.mode() == SessionMode::OnlineMatch)) {
                running = false;
            }
        }

        if (req_step_back && !session.is_move_preview_active()) {
            session.set_paused(true);
            (void)session.step_back_one_frame();
            vfx.clear();
            camera.clear_shake();
            camera.clear_lethal_zoom();
            input.stop_all_rumble();
            ui.hud_impact.reset();
            ui.callout_splash.clear();
        }
        if (req_step_fwd && !session.is_move_preview_active()) {
            session.set_paused(true);
            const GameState prev_step = session.state();
            if (session.step_one_frame(live_inputs, ui.dummy_cfg, 1u)) {
                audio.on_state_step(prev_step, session.state(), session.rules());
                vfx.on_state_step(prev_step, session.state(), session.rules(), ui.highlights.player_color_slots);
                vfx.tick(static_cast<float>(kFixedDt));
            }
        }

        // Update transition baselines cleanly after step controls (preserving callouts just triggered this frame)
        const bool in_preview = session.is_move_preview_active();
        const bool stage_changed = (session.state().stage.stage_id != prev_stage_id);
        const bool mode_changed = (session.mode() != prev_session_mode);
        const bool frame_rewound = (session.state().frame < prev_vfx_sim_frame);
        if (should_clear_callout_splash_on_transition(
                session.mode(), in_preview, prev_in_preview, req_step_back,
                stage_changed, mode_changed, frame_rewound, triggered_callout_this_frame)) {
            ui.callout_splash.clear();
        }
        prev_in_preview = in_preview;
        prev_stage_id = session.state().stage.stage_id;
        prev_session_mode = session.mode();
        prev_vfx_sim_frame = session.state().frame;
        if (smoke_test_frames > 0) {
            prev_countdown_frames = session.state().stage.countdown_frames;
        }

        if (smoke_test_frames == 0 && ui.potg_player.is_active() &&
            should_abort_online_potg(session.mode(), ui.online.client.state())) {
            ui.potg_player.stop();
        }

        bool potg_rendering = false;
        if (smoke_test_frames == 0 && ui.potg_player.is_active()) {
            bool stepped_frame = false;
            ui.potg_player.tick(static_cast<float>(frame_dt), stepped_frame);
            if (ui.potg_player.is_active()) {
                potg_rendering = true;
                if (ui.potg_player.phase() == PotgPhase::Replaying) {
                    if (stepped_frame) {
                        const GameState& p_prev = ui.potg_player.prev_state();
                        const GameState& p_curr = ui.potg_player.curr_state();
                        vfx.on_state_step(p_prev, p_curr, session.rules(), ui.highlights.player_color_slots);
                        audio.on_state_step(p_prev, p_curr, session.rules());
                        if (ui.vfx_enabled) {
                            const CameraShakeImpulse shk =
                                compute_combat_camera_shake(p_prev, p_curr, session.rules());
                            if (shk.trauma > 0.0f) {
                                camera.add_shake(shk.trauma, shk.dir_x, shk.dir_y);
                            }
                        }
                    }
                    vfx.tick(static_cast<float>(frame_dt) * ui.potg_player.time_scale());
                }
            }
        }
        if (prev_potg_active && !ui.potg_player.is_active()) {
            vfx.clear();
            camera.clear_shake();
            camera.clear_lethal_zoom();
            input.swallow_all_held_gamepad_buttons();
            potg_nav_release_guard = true;
            prev_render_state = session.state();
            sim_accum = 0.0;
        }
        prev_potg_active = ui.potg_player.is_active();

        if (smoke_test_frames == 0 && !session.is_paused() && !in_preview && !potg_rendering) {
            vfx.tick(static_cast<float>(frame_dt));
        }
        const float ui_dt = (smoke_test_frames > 0) ? static_cast<float>(kFixedDt) : static_cast<float>(frame_dt);
        anim_time_accum += static_cast<double>(ui_dt);
        ui.ui_anim_time = static_cast<float>(anim_time_accum);
        if (ui.frontend.screen == FrontEndScreen::InMatch && !in_preview) {
            ui.hud_impact.observe(session.state(), session.player_count());
            ui.hud_impact.tick(ui_dt);
            if (!(ui.frontend.pause_menu_open && ui.frontend.local_sim_paused)) {
                ui.callout_splash.tick(ui_dt);
            }
        } else {
            ui.hud_impact.reset();
            ui.callout_splash.clear();
        }

        const bool ui_mutated_state =
            (session.state().frame != frame_before_ui) ||
            (checksum(session.state()) != chk_before_ui);
        const bool rumble_blocked =
            (smoke_test_frames > 0) ||
            (ui.frontend.screen != FrontEndScreen::InMatch) ||
            (ui.frontend.pause_menu_open && ui.frontend.local_sim_paused) ||
            ui.online.modal_open ||
            ui.potg_player.is_active() ||
            session.is_paused() ||
            in_preview;
        if ((rumble_blocked && !potg_rendering) || !ui.vfx_enabled) {
            camera.clear_shake();
            camera.clear_lethal_zoom();
        }
        if (rumble_blocked) {
            if (!prev_rumble_blocked) {
                input.stop_all_rumble();
            }
        }
        prev_rumble_blocked = rumble_blocked;

        if (in_preview || session.is_paused() || ui_mutated_state) {
            prev_render_state = session.state();
            sim_accum = 0.0;
        }

        int vp_w = 0;
        int vp_h = 0;
        SDL_GetWindowSizeInPixels(window, &vp_w, &vp_h);
        const PresentationViewport pv = compute_presentation_viewport(vp_w, vp_h);

        if (potg_rendering) {
            const GameState& p_curr = ui.potg_player.curr_state();
            const bool replaying = (ui.potg_player.phase() == PotgPhase::Replaying);
            const GameState& p_prev = replaying ? ui.potg_player.prev_state() : p_curr;
            const float p_alpha = replaying ? ui.potg_player.interp_alpha() : 1.0f;
            const StageDef& potg_stage = session.rules().stage(
                static_cast<StageId>(std::min<uint8_t>(
                    p_curr.stage.stage_id, static_cast<uint8_t>(kStageCount - 1u))));
            camera.set_config(ui.camera_cfg);
            camera.update_potg(
                p_curr,
                potg_stage,
                ui.potg_player.meta().star_slot,
                ui.potg_player.is_in_slow_mo(),
                static_cast<float>(frame_dt));
            renderer.render(
                p_prev, p_curr, p_alpha,
                session.rules(), camera, pv, RenderOverlays{}, render_tick, ui.highlights,
                (replaying && ui.vfx_enabled) ? &vfx : nullptr,
                static_cast<float>(anim_time_accum));
        } else {
            camera.set_config(ui.camera_cfg);
            const GameState& render_curr = in_preview ? session.preview_state() : session.state();
            const StageDef& stage = session.rules().stage(
                static_cast<StageId>(render_curr.stage.stage_id));
            camera.update(
                render_curr, stage,
                smoke_test_frames > 0 ? static_cast<float>(kFixedDt) : static_cast<float>(frame_dt));

#if EDGECASE_ENABLE_STUDIO
            if (smoke_test_frames == 0 && ui.anim_editor.active) {
                handle_anim_viewport_input(session, ui, camera, pv);
                camera.set_config(ui.camera_cfg);
                camera.update(session.preview_state(), stage, 0.0f);
            }
#endif

            const bool final_in_preview = session.is_move_preview_active();
            const GameState& final_curr = final_in_preview ? session.preview_state() : session.state();
            const GameState& final_prev = final_in_preview ? final_curr : prev_render_state;
            const float interp_alpha =
                (!final_in_preview && !session.is_paused() && ui.render_interpolation && smoke_test_frames == 0)
                    ? std::clamp(static_cast<float>(sim_accum / kFixedDt), 0.0f, 1.0f)
                    : 1.0f;
            renderer.render(
                final_prev, final_curr, interp_alpha,
                session.rules(), camera, pv, ui.overlays, render_tick, ui.highlights,
                (!final_in_preview && ui.vfx_enabled) ? &vfx : nullptr,
                static_cast<float>(anim_time_accum));
        }

        if (smoke_test_frames == 0) {
            draw_offscreen_indicators_overlay(session, camera, ui);
        }

        ImGui::Render();
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        SDL_GL_SwapWindow(window);

        if (smoke_test_frames > 0) {
            const GLenum err = glGetError();
            if (err != GL_NO_ERROR) {
                std::fprintf(stderr, "[smoke] OpenGL error 0x%X on frame %d\n",
                             static_cast<unsigned>(err), rendered_frames);
                had_gl_error = true;
            }
        }

        ++render_tick;
        ++rendered_frames;
        if (smoke_test_frames > 0 && rendered_frames >= smoke_test_frames) {
            running = false;
        }
    }

    const auto final_rb_stats = session.rollback_stats();
    const uint32_t final_sim_frame = session.state().frame;
    const uint64_t final_chk = checksum(session.state());

    if (smoke_test_frames == 0) {
        if (input.consume_controls_dirty() || controls_save_debouncer.is_dirty()) {
            (void)save_controls_file(user_paths.controls_json, input.controls());
        }
        if (ui.online.config_dirty) {
            (void)save_online_config_file(user_paths.online_json, ui.online.config);
        }
        if (ui.audio_settings_dirty || audio_save_debouncer.is_dirty()) {
            (void)save_audio_config_file(user_paths.audio_json, ui.audio_settings);
        }
        if (ui.display_config_dirty || display_save_debouncer.is_dirty()) {
            (void)save_display_config_file(user_paths.display_json, ui.display_config);
        }
        wipe_all_online_passwords(ui.online);
        ui.online.client.disconnect();
        ui.updater.cancel_and_join();
    }

    std::string linux_relaunch_path{};
    if (smoke_test_frames == 0 &&
        should_apply_update_restart(
            ui.request_update_restart,
            user_requested_quit,
            session.mode() == SessionMode::OnlineMatch)) {
        std::string upd_err{};
        if (ui.updater.launch_staged_update_and_prepare_restart(upd_err)) {
            linux_relaunch_path = ui.updater.pending_linux_exec_path();
        } else if (!upd_err.empty()) {
            std::fprintf(stderr, "[edgecase] Failed to apply staged update: %s\n", upd_err.c_str());
        }
    }

    audio.shutdown();
    ImGui_ImplSDL3_SetGamepadMode(ImGui_ImplSDL3_GamepadMode_Manual, nullptr, 0);
    input.shutdown();
    renderer.shutdown();
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplSDL3_Shutdown();
    ImGui::DestroyContext();
    SDL_GL_DestroyContext(gl_ctx);
    SDL_DestroyWindow(window);
    SDL_Quit();

#if defined(__linux__)
    if (!linux_relaunch_path.empty()) {
        std::string arg0 = linux_relaunch_path;
        char* exec_argv[] = {arg0.data(), nullptr};
        ::execv(linux_relaunch_path.c_str(), exec_argv);
    }
#else
    (void)linux_relaunch_path;
#endif

    if (smoke_test_frames > 0) {
        std::printf(
            "[smoke] rendered=%d sim_frame=%u chk=0x%016llX rollbacks=%llu desyncs=%llu gl_err=%d\n",
            rendered_frames,
            final_sim_frame,
            static_cast<unsigned long long>(final_chk),
            static_cast<unsigned long long>(final_rb_stats.rollback_count),
            static_cast<unsigned long long>(final_rb_stats.desync_count),
            had_gl_error ? 1 : 0);
        if (had_gl_error || final_rb_stats.desync_count > 0u || rendered_frames < smoke_test_frames) {
            return 2;
        }
    }
    return 0;
}
