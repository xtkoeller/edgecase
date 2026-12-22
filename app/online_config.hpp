#pragma once

#include <string>

namespace edgecase::app {

#ifndef EDGECASE_DEFAULT_SERVER
#define EDGECASE_DEFAULT_SERVER "127.0.0.1:7777"
#endif

struct OnlineConfig {
    std::string player_name{"Player"};
    std::string server_address{EDGECASE_DEFAULT_SERVER};
    int preferred_character{0};
    int preferred_color{0};
    bool use_default_online_rules{true};

    [[nodiscard]] static OnlineConfig defaults();
};

void sanitize_online_config(OnlineConfig& cfg);
[[nodiscard]] bool save_online_config_file(const std::string& path, const OnlineConfig& cfg);
[[nodiscard]] bool load_online_config_file(const std::string& path, OnlineConfig& out_cfg);

}  // namespace edgecase::app
