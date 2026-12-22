#include "app/online_config.hpp"

#include "net/protocol.hpp"
#include "sim/character.hpp"
#include "sim/input.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace edgecase::app {

namespace {

[[nodiscard]] std::string trim_ascii(std::string_view s) {
    std::size_t a = 0u;
    while (a < s.size() && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r' || s[a] == '\n')) {
        ++a;
    }
    std::size_t b = s.size();
    while (b > a && (s[b - 1u] == ' ' || s[b - 1u] == '\t' || s[b - 1u] == '\r' || s[b - 1u] == '\n')) {
        --b;
    }
    return std::string(s.substr(a, b - a));
}

[[nodiscard]] bool is_all_zero_32(const net::Bytes32& b) noexcept {
    uint8_t acc = 0u;
    for (uint8_t v : b) {
        acc |= v;
    }
    return acc == 0u;
}

}  // namespace

OnlineConfig OnlineConfig::defaults() {
    OnlineConfig cfg{};
    cfg.player_name = "Player";
    cfg.server_address = EDGECASE_DEFAULT_SERVER;
    cfg.custom_server_address = false;
    cfg.preferred_character = 0;
    cfg.preferred_color = 0;
    cfg.use_default_online_rules = true;
    cfg.auth_username.clear();
    cfg.auth_token_hex.clear();
    cfg.auth_token_server.clear();
    cfg.prefer_guest = false;
    return cfg;
}

void OnlineAuthFormDraft::sync_initial_from(const OnlineConfig& cfg) {
    if (!initialized) {
        initialized = true;
        username = net::sanitize_wire_text(cfg.auth_username, net::kMaxPlayerNameLen);
    }
}

void OnlineAuthFormDraft::set_username(std::string_view text) {
    username = net::sanitize_wire_text(text, net::kMaxPlayerNameLen);
}

BrowserAutoFetch consume_browser_tab_auto_fetch(
    int browser_tab,
    bool in_browser,
    bool& leaderboard_fetched,
    bool& profile_fetched,
    bool is_guest,
    std::string_view self_name,
    std::string_view lookup_text,
    std::string& out_profile_target) {
    out_profile_target.clear();
    if (!in_browser) {
        return BrowserAutoFetch::None;
    }
    if (browser_tab == 1 && !leaderboard_fetched) {
        leaderboard_fetched = true;
        return BrowserAutoFetch::Leaderboard;
    }
    if (browser_tab == 2 && !profile_fetched) {
        profile_fetched = true;
        if (!lookup_text.empty()) {
            out_profile_target = net::sanitize_wire_text(lookup_text, net::kMaxPlayerNameLen);
            return BrowserAutoFetch::Profile;
        }
        if (!is_guest && !self_name.empty()) {
            out_profile_target = net::sanitize_wire_text(self_name, net::kMaxPlayerNameLen);
            return BrowserAutoFetch::Profile;
        }
    }
    return BrowserAutoFetch::None;
}

void clear_saved_auth_token(OnlineConfig& cfg) noexcept {
    net::secure_wipe(cfg.auth_token_hex);
    cfg.auth_token_server.clear();
}

void apply_default_server_migration(OnlineConfig& cfg, std::string_view build_default_server) {
    const std::string clean_default = trim_ascii(net::sanitize_wire_text(build_default_server, 96u));
    if (cfg.custom_server_address || clean_default.empty() || clean_default == "127.0.0.1:7777") {
        return;
    }
    const std::string cur = trim_ascii(cfg.server_address);
    if (cur.empty() || cur == "127.0.0.1:7777") {
        cfg.server_address = clean_default;
    }
}

void sanitize_online_config(OnlineConfig& cfg) {
    cfg.player_name = net::sanitize_wire_text(cfg.player_name, net::kMaxPlayerNameLen);
    if (cfg.player_name.empty()) {
        cfg.player_name = "Player";
    }
    cfg.server_address = trim_ascii(net::sanitize_wire_text(cfg.server_address, 96u));
    if (cfg.server_address.empty()) {
        cfg.server_address = EDGECASE_DEFAULT_SERVER;
    }
    cfg.preferred_character = std::clamp(
        cfg.preferred_character, 0, static_cast<int>(sim::kCharacterCount) - 1);
    cfg.preferred_color = std::clamp(
        cfg.preferred_color, 0, static_cast<int>(sim::kMaxPlayers) - 1);

    cfg.auth_username = trim_ascii(net::sanitize_wire_text(cfg.auth_username, net::kMaxPlayerNameLen));
    cfg.auth_token_server = trim_ascii(net::sanitize_wire_text(cfg.auth_token_server, 96u));
    cfg.auth_token_hex = trim_ascii(cfg.auth_token_hex);

    if (!cfg.auth_token_hex.empty()) {
        net::Bytes32 decoded{};
        if (!net::is_valid_username(cfg.auth_username) ||
            cfg.auth_token_server.empty() ||
            !net::from_hex(cfg.auth_token_hex, decoded.data(), decoded.size()) ||
            is_all_zero_32(decoded)) {
            clear_saved_auth_token(cfg);
        } else {
            cfg.auth_token_hex = net::to_hex(decoded.data(), decoded.size());
        }
    } else {
        cfg.auth_token_server.clear();
    }
}

bool has_saved_token_for_server(const OnlineConfig& cfg, net::Bytes32& out_token) noexcept {
    out_token.fill(0u);
    if (!net::is_valid_username(cfg.auth_username) ||
        cfg.auth_token_hex.empty() ||
        cfg.auth_token_server.empty() ||
        cfg.server_address.empty()) {
        return false;
    }
    const std::string cur_srv = net::lowercase_ascii(trim_ascii(cfg.server_address));
    const std::string tok_srv = net::lowercase_ascii(trim_ascii(cfg.auth_token_server));
    if (cur_srv.empty() || cur_srv != tok_srv) {
        return false;
    }
    net::Bytes32 decoded{};
    if (!net::from_hex(cfg.auth_token_hex, decoded.data(), decoded.size()) || is_all_zero_32(decoded)) {
        return false;
    }
    out_token = decoded;
    return true;
}

bool save_online_config_file(const std::string& path, const OnlineConfig& cfg) {
    OnlineConfig clean = cfg;
    sanitize_online_config(clean);

    nlohmann::json root = {
        {"version", 3},
        {"player_name", clean.player_name},
        {"server_address", clean.server_address},
        {"custom_server_address", clean.custom_server_address},
        {"preferred_character", clean.preferred_character},
        {"preferred_color", clean.preferred_color},
        {"use_default_online_rules", clean.use_default_online_rules},
        {"auth_username", clean.auth_username},
        {"auth_token_hex", clean.auth_token_hex},
        {"auth_token_server", clean.auth_token_server},
        {"prefer_guest", clean.prefer_guest},
    };
    const std::string text = root.dump(2);

    const std::filesystem::path target_p(path);
    if (target_p.has_parent_path()) {
        std::error_code dir_ec;
        std::filesystem::create_directories(target_p.parent_path(), dir_ec);
    }

    const std::string tmp_path = path + ".tmp";
    {
        std::ofstream ofs(tmp_path, std::ios::binary | std::ios::trunc);
        if (!ofs.is_open()) {
            return false;
        }
        ofs.write(text.data(), static_cast<std::streamsize>(text.size()));
        ofs.put('\n');
        ofs.flush();
        if (!ofs) {
            ofs.close();
            std::error_code rm_ec;
            std::filesystem::remove(tmp_path, rm_ec);
            return false;
        }
    }
    std::error_code ec;
    std::filesystem::rename(tmp_path, path, ec);
    if (ec) {
        std::error_code rm_ec;
        std::filesystem::remove(path, rm_ec);
        ec.clear();
        std::filesystem::rename(tmp_path, path, ec);
        if (ec) {
            std::filesystem::remove(tmp_path, rm_ec);
            return false;
        }
    }
    return true;
}

bool load_online_config_file(const std::string& path, OnlineConfig& out_cfg) {
    out_cfg = OnlineConfig::defaults();
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs.is_open()) {
        return false;
    }
    std::ostringstream ss;
    ss << ifs.rdbuf();
    try {
        const nlohmann::json root = nlohmann::json::parse(ss.str());
        if (!root.is_object()) {
            return false;
        }
        if (auto it = root.find("player_name"); it != root.end() && it->is_string()) {
            out_cfg.player_name = it->get<std::string>();
        }
        if (auto it = root.find("server_address"); it != root.end() && it->is_string()) {
            out_cfg.server_address = it->get<std::string>();
        }
        if (auto it = root.find("custom_server_address"); it != root.end() && it->is_boolean()) {
            out_cfg.custom_server_address = it->get<bool>();
        } else {
            out_cfg.custom_server_address = false;
        }
        if (auto it = root.find("preferred_character"); it != root.end() && it->is_number_integer()) {
            out_cfg.preferred_character = it->get<int>();
        }
        if (auto it = root.find("preferred_color"); it != root.end() && it->is_number_integer()) {
            out_cfg.preferred_color = it->get<int>();
        }
        if (auto it = root.find("use_default_online_rules"); it != root.end() && it->is_boolean()) {
            out_cfg.use_default_online_rules = it->get<bool>();
        }
        if (auto it = root.find("auth_username"); it != root.end() && it->is_string()) {
            out_cfg.auth_username = it->get<std::string>();
        }
        if (auto it = root.find("auth_token_hex"); it != root.end() && it->is_string()) {
            out_cfg.auth_token_hex = it->get<std::string>();
        }
        if (auto it = root.find("auth_token_server"); it != root.end() && it->is_string()) {
            out_cfg.auth_token_server = it->get<std::string>();
        }
        if (auto it = root.find("prefer_guest"); it != root.end() && it->is_boolean()) {
            out_cfg.prefer_guest = it->get<bool>();
        }
        apply_default_server_migration(out_cfg, EDGECASE_DEFAULT_SERVER);
        sanitize_online_config(out_cfg);
        return true;
    } catch (...) {
        out_cfg = OnlineConfig::defaults();
        return false;
    }
}

}  // namespace edgecase::app
