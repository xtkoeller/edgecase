#pragma once

#include "app/online_config.hpp"
#include "app/session_controller.hpp"
#include "net/online_client.hpp"

#include <cstdint>
#include <string>

namespace edgecase::app {

struct LabUiState;
class InputDriver;
class FeelAudio;

struct OnlineUiState {
    OnlineConfig config{OnlineConfig::defaults()};
    bool config_dirty{false};
    net::OnlineClient client{};
    MatchPresentationMeta presentation{};

    bool modal_open{false};
    bool waiting_for_peers{false};
    bool match_end_reported{false};
    std::string status_banner_msg{};

    // Auth header state (decoupled draft + RAM-only password buffer wiped immediately after submit)
    int auth_mode{0};  // 0 = Sign In, 1 = Register, 2 = Guest
    bool auth_mode_initialized{false};
    OnlineAuthFormDraft auth_form_draft{};
    char auth_password[64]{""};

    // Browser tab & query state
    int browser_tab{0};  // 0 = Open Games, 1 = Leaderboard, 2 = Profile & History
    bool leaderboard_fetched{false};
    bool profile_fetched{false};
    char profile_lookup[24]{""};

    // Server browser / create room form state
    char create_room_name[32]{"Edgecase Arena"};
    char create_password[32]{""};
    int create_stage{0};
    int create_stocks{4};
    int create_max_players{6};
    int create_input_delay{2};
    bool create_ranked{true};
    bool create_hazards_enabled{true};
    bool create_hazards_manual{false};
    int create_items_mode{static_cast<int>(sim::ItemsMode::Med)};
    bool create_items_manual{false};
    bool create_ultimates_enabled{true};
    bool create_ultimates_manual{false};
    bool show_lobby_move_list{false};

    int selected_room_idx{-1};
    bool show_join_pw_prompt{false};
    uint32_t pending_join_room_id{0u};
    char join_password[32]{""};

    // Lobby chat input state
    char chat_input[100]{""};
    std::size_t last_chat_count{0u};
    uint32_t applied_prefs_room_id{0u};
};

[[nodiscard]] uint64_t effective_online_rules_checksum(
    const SessionController& session,
    const OnlineUiState& online) noexcept;

void wipe_online_password_buffer(OnlineUiState& online) noexcept;
void wipe_all_online_passwords(OnlineUiState& online) noexcept;

void sync_online_client_and_session(
    SessionController& session,
    InputDriver& input,
    LabUiState& ui,
    uint64_t now_ms);

void draw_online_overlay_and_results(
    SessionController& session,
    InputDriver& input,
    FeelAudio& audio,
    LabUiState& ui,
    uint64_t now_ms);

void leave_online_match_to_hub(
    SessionController& session,
    LabUiState& ui,
    uint64_t now_ms);

}  // namespace edgecase::app
