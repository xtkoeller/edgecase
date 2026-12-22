#pragma once

#include "net/crypto.hpp"
#include "net/protocol.hpp"

#include <cstdint>
#include <string>
#include <string_view>

namespace edgecase::app {

#ifndef EDGECASE_DEFAULT_SERVER
#define EDGECASE_DEFAULT_SERVER "127.0.0.1:7777"
#endif

struct OnlineConfig {
    std::string player_name{"Player"};
    std::string server_address{EDGECASE_DEFAULT_SERVER};
    bool custom_server_address{false};
    int preferred_character{0};
    int preferred_color{0};
    bool use_default_online_rules{true};

    std::string auth_username{};
    std::string auth_token_hex{};
    std::string auth_token_server{};
    bool prefer_guest{false};

    [[nodiscard]] static OnlineConfig defaults();
};

struct OnlineAuthFormDraft {
    std::string username{};
    bool initialized{false};

    void sync_initial_from(const OnlineConfig& cfg);
    void set_username(std::string_view text);
};

enum class BrowserAutoFetch : uint8_t {
    None = 0,
    Leaderboard = 1,
    Profile = 2,
};

[[nodiscard]] BrowserAutoFetch consume_browser_tab_auto_fetch(
    int browser_tab,
    bool in_browser,
    bool& leaderboard_fetched,
    bool& profile_fetched,
    bool is_guest,
    std::string_view self_name,
    std::string_view lookup_text,
    std::string& out_profile_target);

void apply_default_server_migration(OnlineConfig& cfg, std::string_view build_default_server);
void sanitize_online_config(OnlineConfig& cfg);
void clear_saved_auth_token(OnlineConfig& cfg) noexcept;
[[nodiscard]] bool has_saved_token_for_server(const OnlineConfig& cfg, net::Bytes32& out_token) noexcept;
[[nodiscard]] bool save_online_config_file(const std::string& path, const OnlineConfig& cfg);
[[nodiscard]] bool load_online_config_file(const std::string& path, OnlineConfig& out_cfg);

}  // namespace edgecase::app
