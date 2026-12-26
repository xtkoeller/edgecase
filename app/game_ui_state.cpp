#include "app/game_ui_state.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace edgecase::app {

namespace {

[[nodiscard]] float sanitize_finite(float v, float fallback = 0.0f) noexcept {
    return std::isfinite(v) ? v : fallback;
}

[[nodiscard]] float fixed_to_float(sim::Fixed32 f) noexcept {
    return static_cast<float>(f.raw) / 65536.0f;
}

[[nodiscard]] float callout_duration_for_cue(AnnouncerCue cue) noexcept {
    switch (cue) {
        case AnnouncerCue::Fight: return 1.05f;
        case AnnouncerCue::KO: return 1.15f;
        case AnnouncerCue::FinalTwo: return 1.45f;
        case AnnouncerCue::LastStock: return 1.45f;
        case AnnouncerCue::Game: return 1.65f;
        case AnnouncerCue::Three: return 0.85f;
        case AnnouncerCue::Two: return 0.85f;
        case AnnouncerCue::One: return 0.85f;
    }
    return 1.10f;
}

[[nodiscard]] ui::UiColor callout_accent_for_cue(AnnouncerCue cue) noexcept {
    switch (cue) {
        case AnnouncerCue::Fight: return ui::kAccentOrange;
        case AnnouncerCue::KO: return ui::kStatusDanger;
        case AnnouncerCue::FinalTwo: return ui::kAccentAmber;
        case AnnouncerCue::LastStock: return ui::kAccentAmber;
        case AnnouncerCue::Game: return ui::kAccentOrange;
        case AnnouncerCue::Three: return ui::kAccentAmber;
        case AnnouncerCue::Two: return ui::kAccentAmber;
        case AnnouncerCue::One: return ui::kAccentOrange;
    }
    return ui::kAccentOrange;
}

}  // namespace

bool is_frontend_blocking_gameplay(
    const FrontEndState& fe,
    bool online_modal_open) noexcept {
    return (fe.screen != FrontEndScreen::InMatch) ||
           online_modal_open ||
           (fe.pause_menu_open && fe.local_sim_paused);
}

void ScreenFocusTracker::update(
    FrontEndScreen screen,
    bool pause_open,
    bool online_menu_open,
    bool results_visible,
    bool setup_ml_open,
    bool lobby_ml_open,
    bool online_in_browser) noexcept {
    reset_title = false;
    reset_local_setup = false;
    reset_settings = false;
    reset_online = false;
    reset_start_menu = false;
    reset_results = false;
    reset_move_list_modal = false;

    const bool screen_changed = !initialized || (screen != last_screen);
    if (screen_changed) {
        switch (screen) {
            case FrontEndScreen::Title: reset_title = true; break;
            case FrontEndScreen::LocalSetup: reset_local_setup = true; break;
            case FrontEndScreen::Settings: reset_settings = true; break;
            case FrontEndScreen::Online: reset_online = true; break;
            case FrontEndScreen::InMatch: break;
        }
    }
    if ((online_in_browser && !last_online_in_browser) && screen == FrontEndScreen::Online) {
        reset_online = true;
    }
    if ((pause_open && !last_pause_open) || (online_menu_open && !last_online_menu_open)) {
        reset_start_menu = true;
    }
    if (results_visible && !last_results_visible) {
        reset_results = true;
    }
    if ((setup_ml_open && !last_setup_ml_open) || (lobby_ml_open && !last_lobby_ml_open)) {
        reset_move_list_modal = true;
    }

    last_screen = screen;
    last_pause_open = pause_open;
    last_online_menu_open = online_menu_open;
    last_results_visible = results_visible;
    last_setup_ml_open = setup_ml_open;
    last_lobby_ml_open = lobby_ml_open;
    last_online_in_browser = online_in_browser;
    initialized = true;
}

int cycle_tab_index(int current, int delta, int tab_count) noexcept {
    if (tab_count <= 0) {
        return 0;
    }
    const int step = delta % tab_count;
    return (((current % tab_count) + tab_count + step) % tab_count);
}

bool should_enable_imgui_gamepad_nav(
    const FrontEndState& fe,
    bool online_modal_open,
    bool results_visible,
    bool rebinding_active,
    bool potg_active) noexcept {
    if (rebinding_active || potg_active) {
        return false;
    }
    if (fe.screen != FrontEndScreen::InMatch) {
        return true;
    }
    return fe.pause_menu_open || fe.online_match_menu_open || online_modal_open || results_visible;
}

bool should_abort_online_potg(
    SessionMode mode,
    net::OnlineClientState client_state) noexcept {
    return (mode == SessionMode::OnlineMatch) &&
           (client_state != net::OnlineClientState::InMatch);
}

void reset_potg_lifecycle_state(
    PotgRecorder& recorder,
    PotgPlayer& player,
    bool& auto_played_for_match,
    bool& replay_requested,
    uint32_t& last_online_frame,
    bool& has_prev_online_state) noexcept {
    // Always stop PotgPlayer BEFORE resetting PotgRecorder so its non-owning pointer never sees reset state.
    player.stop();
    recorder.reset();
    auto_played_for_match = false;
    replay_requested = false;
    last_online_frame = 0u;
    has_prev_online_state = false;
}

GamepadCancelAction evaluate_gamepad_cancel_action(
    const FrontEndState& fe,
    bool online_modal_open,
    bool typing_text,
    bool rebinding_active,
    bool popup_open) noexcept {
    if (typing_text || rebinding_active || popup_open) {
        return GamepadCancelAction::None;
    }
    if (fe.screen == FrontEndScreen::Settings) {
        return GamepadCancelAction::CloseSettings;
    }
    if (fe.screen == FrontEndScreen::LocalSetup) {
        return GamepadCancelAction::BackToTitle;
    }
    if (fe.screen == FrontEndScreen::Online || online_modal_open) {
        return GamepadCancelAction::OnlineEscape;
    }
    if (fe.screen == FrontEndScreen::InMatch) {
        if (fe.online_match_menu_open) {
            return GamepadCancelAction::CloseOnlineMatchMenu;
        }
        if (fe.pause_menu_open) {
            return GamepadCancelAction::ClosePause;
        }
    }
    return GamepadCancelAction::None;
}

bool can_toggle_lab_drawer(
    const FrontEndState& fe,
    bool online_modal_open) noexcept {
    return (fe.screen == FrontEndScreen::InMatch) &&
           !fe.pause_menu_open &&
           !fe.online_match_menu_open &&
           !online_modal_open;
}

bool toggle_online_match_menu(
    FrontEndState& fe,
    bool& show_lab_drawer,
    SessionMode mode,
    bool match_results_visible) noexcept {
    if (!can_toggle_online_match_menu(fe.screen, mode, match_results_visible)) {
        return false;
    }
    fe.online_match_menu_open = !fe.online_match_menu_open;
    if (fe.online_match_menu_open) {
        show_lab_drawer = false;
    } else {
        fe.show_controls_cheatsheet = false;
    }
    return true;
}

void reset_online_leave_match_flags(
    bool& use_player_names,
    bool& match_end_reported,
    bool& leaderboard_fetched,
    bool& profile_fetched,
    std::array<uint8_t, sim::kMaxPlayers>& active_color_slots,
    const std::array<uint8_t, sim::kMaxPlayers>& local_color_slots) noexcept {
    use_player_names = false;
    match_end_reported = false;
    leaderboard_fetched = false;
    profile_fetched = false;
    active_color_slots = local_color_slots;
    sanitize_local_color_slots(active_color_slots);
}

void open_settings(FrontEndState& fe, int initial_tab) noexcept {
    if (fe.screen != FrontEndScreen::Settings) {
        fe.settings_return_screen = fe.screen;
    }
    fe.settings_tab = std::clamp(initial_tab, 0, 1);
    fe.screen = FrontEndScreen::Settings;
}

void close_settings(FrontEndState& fe) noexcept {
    fe.screen = fe.settings_return_screen;
}

void enter_online_screen(FrontEndState& fe, bool& online_modal_open) noexcept {
    fe.screen = FrontEndScreen::Online;
    fe.pause_menu_open = false;
    fe.local_sim_paused = false;
    online_modal_open = true;
}

void leave_online_screen(FrontEndState& fe, bool& online_modal_open) noexcept {
    online_modal_open = false;
    fe.screen = FrontEndScreen::Title;
}

OnlineEscapeAction evaluate_online_escape(net::OnlineClientState state) noexcept {
    switch (state) {
        case net::OnlineClientState::Disconnected:
            return OnlineEscapeAction::CloseToTitleWipePassword;
        case net::OnlineClientState::Connecting:
            return OnlineEscapeAction::DisconnectAndCloseToTitle;
        case net::OnlineClientState::InBrowser:
            return OnlineEscapeAction::CloseToTitleKeepConnection;
        case net::OnlineClientState::InLobby:
            return OnlineEscapeAction::None;
        case net::OnlineClientState::InMatch:
        case net::OnlineClientState::PostMatch:
            return OnlineEscapeAction::CloseToTitleWipePassword;
    }
    return OnlineEscapeAction::CloseToTitleWipePassword;
}

bool should_clear_callout_splash_on_transition(
    SessionMode mode,
    bool in_preview,
    bool prev_in_preview,
    bool req_step_back,
    bool stage_changed,
    bool mode_changed,
    bool frame_rewound,
    bool just_triggered_this_frame) noexcept {
    if (just_triggered_this_frame) {
        return false;
    }
    if (in_preview != prev_in_preview || stage_changed || mode_changed) {
        return true;
    }
    if (mode == SessionMode::OnlineMatch) {
        // Online rollback rewinds must not wipe active KO / Final Two / Last Life splashes.
        return false;
    }
    return req_step_back || frame_rewound;
}

bool can_toggle_local_pause_menu(
    FrontEndScreen screen,
    SessionMode mode,
    bool match_results_visible) noexcept {
    return (screen == FrontEndScreen::InMatch) &&
           (mode != SessionMode::OnlineMatch) &&
           !match_results_visible;
}

bool can_toggle_online_match_menu(
    FrontEndScreen screen,
    SessionMode mode,
    bool match_results_visible) noexcept {
    return (screen == FrontEndScreen::InMatch) &&
           (mode == SessionMode::OnlineMatch) &&
           !match_results_visible;
}

bool should_suppress_slot_gameplay_input(
    const FrontEndState& fe,
    bool online_modal_open,
    SessionMode mode,
    std::size_t slot) noexcept {
    if (slot >= sim::kMaxPlayers) {
        return false;
    }
    if (fe.screen != FrontEndScreen::InMatch || online_modal_open) {
        return true;
    }
    if (mode == SessionMode::OnlineMatch) {
        return fe.online_match_menu_open && (slot == static_cast<std::size_t>(fe.start_menu_owner_slot));
    }
    if (fe.pause_menu_open) {
        if (fe.local_sim_paused) {
            return true;
        }
        return slot == static_cast<std::size_t>(fe.start_menu_owner_slot);
    }
    return false;
}

uint8_t compute_suppressed_slot_mask(
    const FrontEndState& fe,
    bool online_modal_open,
    SessionMode mode) noexcept {
    uint8_t mask = 0u;
    for (std::size_t i = 0u; i < sim::kMaxPlayers; ++i) {
        if (should_suppress_slot_gameplay_input(fe, online_modal_open, mode, i)) {
            mask = static_cast<uint8_t>(mask | static_cast<uint8_t>(1u << i));
        }
    }
    return mask;
}

bool should_suppress_local_match_inputs(
    const FrontEndState& fe,
    bool online_modal_open,
    SessionMode mode) noexcept {
    if (is_frontend_blocking_gameplay(fe, online_modal_open)) {
        return true;
    }
    return (mode == SessionMode::OnlineMatch) && fe.online_match_menu_open;
}

bool should_auto_close_online_match_menu(
    SessionMode mode,
    bool results_visible,
    bool peer_disconnected) noexcept {
    return (mode != SessionMode::OnlineMatch) || results_visible || peer_disconnected;
}

bool should_request_restart_from_updater(
    UpdaterPhase phase,
    SessionMode mode) noexcept {
    return (phase == UpdaterPhase::ReadyToRestart) &&
           (mode != SessionMode::OnlineMatch);
}

void secure_wipe_char_buffer(char* buf, std::size_t len) noexcept {
    if (buf == nullptr || len == 0u) {
        return;
    }
    volatile char* p = buf;
    for (std::size_t i = 0u; i < len; ++i) {
        p[i] = '\0';
    }
}

std::string truncate_ui_label(std::string_view text, std::size_t max_chars) {
    if (max_chars == 0u) {
        return {};
    }
    if (text.size() <= max_chars) {
        return std::string(text);
    }
    if (max_chars <= 3u) {
        return std::string(text.substr(0u, max_chars));
    }
    std::string out(text.substr(0u, max_chars - 3u));
    out += "...";
    return out;
}

std::size_t resolve_projectile_color_slot(
    int8_t owner,
    const std::array<uint8_t, sim::kMaxPlayers>& color_slots) noexcept {
    const std::size_t idx =
        (owner >= 0 && static_cast<std::size_t>(owner) < sim::kMaxPlayers)
            ? static_cast<std::size_t>(owner)
            : 0u;
    return static_cast<std::size_t>(color_slots[idx]) % sim::kMaxPlayers;
}

void sanitize_local_color_slots(std::array<uint8_t, sim::kMaxPlayers>& slots) noexcept {
    for (uint8_t& c : slots) {
        c = static_cast<uint8_t>(c % sim::kMaxPlayers);
    }
}

ChamferPoly compute_chamfer_polygon(
    float x0,
    float y0,
    float x1,
    float y1,
    float cut_tl,
    float cut_tr,
    float cut_br,
    float cut_bl) noexcept {
    const float sx0 = sanitize_finite(x0, 0.0f);
    const float sy0 = sanitize_finite(y0, 0.0f);
    const float sx1 = sanitize_finite(x1, sx0);
    const float sy1 = sanitize_finite(y1, sy0);

    if (sx1 <= sx0 || sy1 <= sy0) {
        ChamferPoly deg{};
        deg.pts[0] = ChamferVec2{sx0, sy0};
        deg.pts[1] = ChamferVec2{sx0, sy0};
        deg.pts[2] = ChamferVec2{sx0, sy0};
        deg.pts[3] = ChamferVec2{sx0, sy0};
        deg.count = 4;
        return deg;
    }

    const float left = sx0;
    const float right = sx1;
    const float top = sy0;
    const float bottom = sy1;

    const float w = right - left;
    const float h = bottom - top;
    const float max_cut = 0.45f * std::min(w, h);

    auto clamp_cut = [&](float c) noexcept -> float {
        if (!std::isfinite(c) || c <= 0.0f || max_cut <= 1e-4f) {
            return 0.0f;
        }
        return std::min(c, max_cut);
    };

    const float tl = clamp_cut(cut_tl);
    const float tr = clamp_cut(cut_tr);
    const float br = clamp_cut(cut_br);
    const float bl = clamp_cut(cut_bl);

    ChamferPoly poly{};
    auto push = [&](float px, float py) noexcept {
        if (poly.count < 8) {
            poly.pts[static_cast<std::size_t>(poly.count++)] = ChamferVec2{px, py};
        }
    };

    // Clockwise order in screen coordinates (Y grows downward)
    if (tl > 0.0f) {
        push(left + tl, top);
    } else {
        push(left, top);
    }
    if (tr > 0.0f) {
        push(right - tr, top);
        push(right, top + tr);
    } else {
        push(right, top);
    }
    if (br > 0.0f) {
        push(right, bottom - br);
        push(right - br, bottom);
    } else {
        push(right, bottom);
    }
    if (bl > 0.0f) {
        push(left + bl, bottom);
        push(left, bottom - bl);
    } else {
        push(left, bottom);
    }
    if (tl > 0.0f) {
        push(left, top + tl);
    }

    return poly;
}

void HudImpactTracker::reset() noexcept {
    has_last_frame_ = false;
    last_frame_ = 0u;
    slots_ = {};
}

void HudImpactTracker::observe(const sim::GameState& state, uint8_t player_count) noexcept {
    const bool reset_baselines =
        !has_last_frame_ ||
        (state.frame == 0u && last_frame_ > 0u) ||
        (state.frame < last_frame_);

    has_last_frame_ = true;
    last_frame_ = state.frame;

    const std::size_t count = std::min<std::size_t>(player_count, sim::kMaxPlayers);
    for (std::size_t i = 0u; i < count; ++i) {
        const sim::FighterState& f = state.fighters[i];
        SlotState& s = slots_[i];
        const float dmg = fixed_to_float(f.damage);
        const uint8_t active = (f.active != 0u && f.action_state != sim::ActionState::Inactive) ? 1u : 0u;
        const uint8_t in_respawn =
            (f.action_state == sim::ActionState::KoDelay ||
             f.action_state == sim::ActionState::Respawn)
                ? 1u
                : 0u;

        if (reset_baselines || !s.initialized) {
            s.prev_damage = dmg;
            s.prev_stocks = f.stocks;
            s.prev_active = active;
            s.prev_respawn = in_respawn;
            s.initialized = true;
            if (reset_baselines) {
                s.hit_flash = 0.0f;
                s.ko_flash = 0.0f;
                s.pop_amount = 0.0f;
                s.shake_amp = 0.0f;
            }
            continue;
        }

        const float dmg_delta = dmg - s.prev_damage;
        if (dmg_delta > 0.05f) {
            const float intensity = std::clamp(0.30f + dmg_delta * 0.045f, 0.30f, 1.0f);
            s.hit_flash = std::max(s.hit_flash, intensity);
            s.pop_amount = std::max(s.pop_amount, intensity);
            s.shake_amp = std::max(s.shake_amp, 3.0f + intensity * 8.5f);
        }

        const bool lost_stock =
            (s.prev_active != 0u && active == 0u) ||
            (s.prev_active != 0u && f.stocks < s.prev_stocks) ||
            (in_respawn != 0u && s.prev_respawn == 0u);
        if (lost_stock) {
            s.ko_flash = 1.0f;
            s.shake_amp = std::max(s.shake_amp, 12.0f);
            s.pop_amount = std::max(s.pop_amount, 0.75f);
        }

        s.prev_damage = dmg;
        s.prev_stocks = f.stocks;
        s.prev_active = active;
        s.prev_respawn = in_respawn;
    }

    for (std::size_t i = count; i < sim::kMaxPlayers; ++i) {
        slots_[i] = SlotState{};
    }
}

void HudImpactTracker::tick(float dt) noexcept {
    if (!std::isfinite(dt) || dt <= 0.0f) {
        return;
    }
    const float clamped_dt = std::min(dt, 0.10f);
    const float hit_decay = std::exp(-clamped_dt * 9.5f);
    const float ko_decay = std::exp(-clamped_dt * 5.0f);
    const float pop_decay = std::exp(-clamped_dt * 8.5f);
    const float shake_decay = std::exp(-clamped_dt * 11.0f);

    for (SlotState& s : slots_) {
        s.hit_flash *= hit_decay;
        s.ko_flash *= ko_decay;
        s.pop_amount *= pop_decay;
        s.shake_amp *= shake_decay;

        if (s.hit_flash < 0.002f) s.hit_flash = 0.0f;
        if (s.ko_flash < 0.002f) s.ko_flash = 0.0f;
        if (s.pop_amount < 0.002f) s.pop_amount = 0.0f;
        if (s.shake_amp < 0.05f) s.shake_amp = 0.0f;

        if (s.shake_amp > 0.0f) {
            s.shake_phase += clamped_dt * 56.0f;
            if (s.shake_phase > 6283.0f) {
                s.shake_phase -= 6283.0f;
            }
        }
    }
}

HudFighterVisual HudImpactTracker::visual(std::size_t slot) const noexcept {
    if (slot >= sim::kMaxPlayers) {
        return HudFighterVisual{};
    }
    const SlotState& s = slots_[slot];
    HudFighterVisual out{};
    out.hit_flash = s.hit_flash;
    out.ko_flash = s.ko_flash;
    out.pop_amount = s.pop_amount;
    if (s.shake_amp > 0.0f) {
        out.shake_x = std::sin(s.shake_phase) * s.shake_amp;
        out.shake_y = std::cos(s.shake_phase * 1.37f) * s.shake_amp * 0.55f;
    }
    return out;
}

void CalloutSplashState::trigger(AnnouncerCue cue) noexcept {
    active_ = true;
    cue_ = cue;
    elapsed_ = 0.0f;
    duration_ = callout_duration_for_cue(cue);
}

void CalloutSplashState::clear() noexcept {
    active_ = false;
    elapsed_ = 0.0f;
}

void CalloutSplashState::tick(float dt) noexcept {
    if (!active_ || !std::isfinite(dt) || dt <= 0.0f) {
        return;
    }
    elapsed_ += std::min(dt, 0.10f);
    if (elapsed_ >= duration_) {
        active_ = false;
        elapsed_ = duration_;
    }
}

CalloutSplashSample CalloutSplashState::sample() const noexcept {
    CalloutSplashSample out{};
    if (!active_ || duration_ <= 0.0f) {
        return out;
    }

    const float u = std::clamp(elapsed_ / duration_, 0.0f, 1.0f);
    out.active = true;
    out.text = announcer_cue_label(cue_);
    out.accent = callout_accent_for_cue(cue_);

    constexpr float kInEnd = 0.13f;
    constexpr float kHoldEnd = 0.78f;

    if (u < kInEnd) {
        const float t = u / kInEnd;
        const float inv = 1.0f - t;
        const float ease_out = 1.0f - inv * inv * inv;
        out.alpha = std::clamp(t * 2.4f, 0.0f, 1.0f);
        // Overshoot slam: 1.85 -> 0.96 -> 1.00
        out.text_scale = 1.85f - 0.89f * ease_out + 0.04f * std::sin(t * 3.14159265f);
        out.ribbon_expand = ease_out;
        out.slide_x = (1.0f - ease_out) * -36.0f;
    } else if (u < kHoldEnd) {
        const float t = (u - kInEnd) / (kHoldEnd - kInEnd);
        out.alpha = 1.0f;
        out.text_scale = 0.99f + 0.055f * t;
        out.ribbon_expand = 1.0f;
        out.slide_x = 0.0f;
    } else {
        const float t = (u - kHoldEnd) / (1.0f - kHoldEnd);
        const float ease_in = t * t;
        out.alpha = std::clamp(1.0f - t, 0.0f, 1.0f);
        out.text_scale = 1.045f + 0.22f * ease_in;
        out.ribbon_expand = 1.0f - 0.25f * ease_in;
        out.slide_x = 42.0f * ease_in;
    }

    return out;
}

bool should_draw_offscreen_indicators(
    FrontEndScreen screen,
    bool pause_menu_open,
    bool move_preview_active,
    bool online_modal_open,
    bool results_visible,
    bool anim_editor_active,
    bool music_editor_active,
    bool potg_active) noexcept {
    return (screen == FrontEndScreen::InMatch) &&
           !pause_menu_open &&
           !move_preview_active &&
           !online_modal_open &&
           !results_visible &&
           !anim_editor_active &&
           !music_editor_active &&
           !potg_active;
}

OffscreenIndicator compute_offscreen_indicator(
    uint8_t player_slot,
    uint8_t color_slot,
    float proj_sx,
    float proj_sy,
    bool in_front_of_camera,
    float damage_pct,
    float disp_w,
    float disp_h,
    float margin,
    float bottom_safe_margin,
    float right_safe_margin) noexcept {
    OffscreenIndicator out{};
    out.player_slot = player_slot;
    out.color_slot = static_cast<uint8_t>(color_slot % sim::kMaxPlayers);
    out.damage_pct = std::max(0.0f, sanitize_finite(damage_pct, 0.0f));

    if (!std::isfinite(disp_w) || !std::isfinite(disp_h) || disp_w <= 1.0f || disp_h <= 1.0f) {
        return out;
    }
    if (!std::isfinite(proj_sx) || !std::isfinite(proj_sy)) {
        return out;
    }

    constexpr float kOnscreenPad = 12.0f;
    const float pad_x = (disp_w > 2.0f * kOnscreenPad) ? kOnscreenPad : 0.0f;
    const float pad_y = (disp_h > 2.0f * kOnscreenPad) ? kOnscreenPad : 0.0f;
    if (in_front_of_camera &&
        proj_sx >= pad_x && proj_sx <= (disp_w - pad_x) &&
        proj_sy >= pad_y && proj_sy <= (disp_h - pad_y)) {
        return out;
    }

    const float m_l = std::max(0.0f, sanitize_finite(margin, 38.0f));
    const float m_t = m_l;
    const float m_b = std::max(m_l, sanitize_finite(bottom_safe_margin, 140.0f));
    const float m_r = std::max(m_l, sanitize_finite(right_safe_margin, 38.0f));

    float x_min = m_l;
    float x_max = disp_w - m_r;
    if (x_min > x_max) {
        x_min = x_max = disp_w * 0.5f;
    }
    float y_min = m_t;
    float y_max = disp_h - m_b;
    if (y_min > y_max) {
        y_min = y_max = disp_h * 0.5f;
    }

    const float ox = std::clamp(disp_w * 0.5f, x_min, x_max);
    const float oy = std::clamp(disp_h * 0.5f, y_min, y_max);

    float vx = proj_sx - ox;
    float vy = proj_sy - oy;
    if (!in_front_of_camera) {
        vx = -vx;
        vy = -vy;
    }
    const float dist = std::hypot(vx, vy);
    float dx = 0.0f;
    float dy = -1.0f;
    if (dist > 1e-4f) {
        dx = vx / dist;
        dy = vy / dist;
    }

    float t_hit = 1e30f;
    if (dx > 1e-6f) {
        t_hit = std::min(t_hit, (x_max - ox) / dx);
    } else if (dx < -1e-6f) {
        t_hit = std::min(t_hit, (x_min - ox) / dx);
    }
    if (dy > 1e-6f) {
        t_hit = std::min(t_hit, (y_max - oy) / dy);
    } else if (dy < -1e-6f) {
        t_hit = std::min(t_hit, (y_min - oy) / dy);
    }
    if (!std::isfinite(t_hit) || t_hit > 1e29f || t_hit < 0.0f) {
        t_hit = 0.0f;
    }

    out.visible = true;
    out.screen_x = std::clamp(ox + dx * t_hit, x_min, x_max);
    out.screen_y = std::clamp(oy + dy * t_hit, y_min, y_max);
    out.dir_x = dx;
    out.dir_y = dy;

    const float far_x = std::max(0.0f, std::max(-proj_sx, proj_sx - disp_w));
    const float far_y = std::max(0.0f, std::max(-proj_sy, proj_sy - disp_h));
    const bool far_offscreen = !in_front_of_camera || (far_x > disp_w * 0.25f) || (far_y > disp_h * 0.25f);
    out.urgent = (out.damage_pct >= 100.0f) || far_offscreen;
    return out;
}

HudCopyBadgeRect compute_hud_copy_badge_rect(
    float card_x,
    float card_y,
    float card_w,
    bool compact) noexcept {
    const float pill_h = compact ? 16.0f : 18.0f;
    const float desired_w = compact ? 92.0f : 126.0f;
    const float w = std::min(desired_w, std::max(40.0f, card_w));
    const float y1 = std::max(pill_h + 2.0f, card_y - 4.0f);
    return HudCopyBadgeRect{card_x, y1 - pill_h, card_x + w, y1};
}

namespace {

[[nodiscard]] const char* special_kit_tag(const sim::MoveDef& mv, sim::MoveId slot) noexcept {
    switch (mv.special_behavior) {
        case sim::SpecialBehavior::ChargePunch: return "Windup";
        case sim::SpecialBehavior::SeismicWave: return "Seismic";
        case sim::SpecialBehavior::InhaleCopy: return "Inhale";
        case sim::SpecialBehavior::Reflector: return "Reflector";
        case sim::SpecialBehavior::MultiHitRise: return "Spiral";
        case sim::SpecialBehavior::CounterRiposte: return "Counter";
        case sim::SpecialBehavior::CommandGrabRise: return "Grapple";
        case sim::SpecialBehavior::SplitDiveKick: return "Dive Kick";
        case sim::SpecialBehavior::AimableDashRise: return "Thruster";
        case sim::SpecialBehavior::ArcPlungeWave: return "Crescent";
        case sim::SpecialBehavior::MonolithDrop: return "Monolith";
        case sim::SpecialBehavior::HelicopterSpin: return "Lariat";
        case sim::SpecialBehavior::DrumSlam: return "Tremor";
        case sim::SpecialBehavior::ArmoredRise: return "Bastion";
        case sim::SpecialBehavior::CitadelAnchor: return "Citadel";
        case sim::SpecialBehavior::Standard:
        default:
            break;
    }
    if (slot == sim::MoveId::NeutralSpecial) {
        if (mv.spawns_projectile != 0u) {
            return (mv.proj_speed.raw >= sim::Fixed32::from_ratio(60, 100).raw)
                       ? "Laser"
                       : "Projectile";
        }
        return "Melee";
    }
    if (slot == sim::MoveId::UpSpecial) {
        return "Rise";
    }
    return (mv.spawns_projectile != 0u) ? "Shot" : "Strike";
}

}  // namespace

std::string fighter_special_summary(const sim::CharacterDef& ch) {
    const sim::MoveDef& nb = ch.moves[static_cast<std::size_t>(sim::MoveId::NeutralSpecial)];
    const sim::MoveDef& ub = ch.moves[static_cast<std::size_t>(sim::MoveId::UpSpecial)];
    const sim::MoveDef& db = ch.moves[static_cast<std::size_t>(sim::MoveId::DownSpecial)];
    std::string out;
    out.reserve(36u);
    out += special_kit_tag(nb, sim::MoveId::NeutralSpecial);
    out += " | ";
    out += special_kit_tag(ub, sim::MoveId::UpSpecial);
    out += " | ";
    out += special_kit_tag(db, sim::MoveId::DownSpecial);
    return out;
}

std::string format_local_slot_label(
    std::size_t slot,
    uint8_t cpu_level,
    bool is_dummy) {
    char buf[32]{};
    const unsigned pnum = static_cast<unsigned>(slot + 1u);
    if (is_dummy) {
        std::snprintf(buf, sizeof(buf), "P%u DUMMY", pnum);
    } else if (cpu_level > 0u) {
        const unsigned clamped = static_cast<unsigned>(std::clamp<int>(
            static_cast<int>(cpu_level),
            static_cast<int>(sim::kMinCpuLevel),
            static_cast<int>(sim::kMaxCpuLevel)));
        std::snprintf(buf, sizeof(buf), "P%u CPU-%u", pnum, clamped);
    } else {
        std::snprintf(buf, sizeof(buf), "P%u", pnum);
    }
    return std::string(buf);
}

OnlineHeaderLayout compute_online_header_layout(
    float content_w,
    float left_group_w,
    float right_group_w,
    float min_gap) noexcept {
    const float cw = std::max(0.0f, sanitize_finite(content_w));
    const float lw = std::max(0.0f, sanitize_finite(left_group_w));
    const float rw = std::max(0.0f, sanitize_finite(right_group_w));
    const float gap = std::max(0.0f, sanitize_finite(min_gap));
    if (lw + gap + rw <= cw + 1e-3f) {
        const float rx = std::max(lw + gap, cw - rw);
        return OnlineHeaderLayout{false, rx};
    }
    return OnlineHeaderLayout{true, 0.0f};
}

UiPlayfieldRect resolve_playfield_rect(
    const PresentationViewport& vp,
    float disp_w,
    float disp_h) noexcept {
    if (vp.w > 0 && vp.h > 0) {
        return UiPlayfieldRect{
            static_cast<float>(vp.x),
            static_cast<float>(vp.y),
            static_cast<float>(vp.w),
            static_cast<float>(vp.h),
        };
    }
    return UiPlayfieldRect{
        0.0f,
        0.0f,
        std::max(0.0f, sanitize_finite(disp_w)),
        std::max(0.0f, sanitize_finite(disp_h)),
    };
}

SplitPaneWidths compute_split_pane_widths(
    float body_w,
    float left_ratio,
    float gap,
    float min_right_w) noexcept {
    const float bw = std::max(0.0f, sanitize_finite(body_w));
    const float g = std::max(0.0f, sanitize_finite(gap));
    const float usable = std::max(0.0f, bw - g);
    const float mr = std::min(usable, std::max(0.0f, sanitize_finite(min_right_w)));
    const float ratio = std::clamp(sanitize_finite(left_ratio, 0.5f), 0.1f, 0.9f);
    float lw = std::floor(usable * ratio);
    if (usable - lw < mr) {
        lw = std::max(0.0f, std::floor(usable - mr));
    }
    const float rw = std::max(0.0f, usable - lw);
    return SplitPaneWidths{lw, rw};
}

std::string format_combo_slot_label(
    const std::string* names,
    std::size_t count,
    std::size_t idx) {
    char slot_buf[32]{};
    std::snprintf(slot_buf, sizeof(slot_buf), "Slot %zu", idx + 1u);
    if (names == nullptr || idx >= count || names[idx].empty()) {
        return std::string(slot_buf);
    }
    const std::string& cur = names[idx];
    bool has_duplicate = false;
    for (std::size_t j = 0u; j < count; ++j) {
        if (j != idx && names[j] == cur) {
            has_duplicate = true;
            break;
        }
    }
    if (!has_duplicate) {
        return cur;
    }
    return cur + " (" + slot_buf + ")";
}

std::string format_custom_slot_badge(std::size_t char_idx) {
    if (char_idx < sim::kBuiltInCharacterCount || char_idx >= sim::kCharacterCount) {
        return {};
    }
    char buf[16]{};
    const std::size_t slot_num = char_idx - (sim::kBuiltInCharacterCount - 1u);
    std::snprintf(buf, sizeof(buf), "C%zu", slot_num);
    return std::string(buf);
}

int compute_portrait_picker_columns(
    float avail_w,
    float card_w,
    float gap,
    std::size_t builtin_count) noexcept {
    if (builtin_count <= 1u) {
        return 1;
    }
    const float safe_card = std::max(1.0f, sanitize_finite(card_w, 48.0f));
    const float safe_gap = std::max(0.0f, sanitize_finite(gap, 0.0f));
    const float safe_avail = std::max(safe_card, sanitize_finite(avail_w, safe_card));
    const int max_cols = static_cast<int>(builtin_count);
    const int raw_cols = std::clamp(
        static_cast<int>(std::floor((safe_avail + safe_gap) / (safe_card + safe_gap))),
        2,
        max_cols);
    if (max_cols == 9) {
        return (raw_cols >= 9) ? 9 : 3;
    }
    for (int c = raw_cols; c >= 2; --c) {
        if ((max_cols % c) == 0) {
            return c;
        }
    }
    return raw_cols;
}

PortraitPickerCellHeight compute_portrait_picker_cell_height(
    int rows,
    bool compact_card) noexcept {
    if (rows >= 3) {
        return PortraitPickerCellHeight{
            compact_card ? 30.0f : 38.0f,
            13.0f,
            3.0f,
        };
    }
    return PortraitPickerCellHeight{
        compact_card ? 44.0f : 54.0f,
        15.0f,
        4.0f,
    };
}

}  // namespace edgecase::app
