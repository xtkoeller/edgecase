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

OnlineConfig OnlineConfig::defaults() {
    OnlineConfig cfg{};
    cfg.player_name = "Player";
    cfg.server_address = EDGECASE_DEFAULT_SERVER;
    cfg.preferred_character = 0;
    cfg.preferred_color = 0;
    cfg.use_default_online_rules = true;
    return cfg;
}

void sanitize_online_config(OnlineConfig& cfg) {
    cfg.player_name = net::sanitize_wire_text(cfg.player_name, net::kMaxPlayerNameLen);
    if (cfg.player_name.empty()) {
        cfg.player_name = "Player";
    }
    cfg.server_address = net::sanitize_wire_text(cfg.server_address, 96u);
    if (cfg.server_address.empty()) {
        cfg.server_address = EDGECASE_DEFAULT_SERVER;
    }
    cfg.preferred_character = std::clamp(
        cfg.preferred_character, 0, static_cast<int>(sim::kCharacterCount) - 1);
    cfg.preferred_color = std::clamp(
        cfg.preferred_color, 0, static_cast<int>(sim::kMaxPlayers) - 1);
}

bool save_online_config_file(const std::string& path, const OnlineConfig& cfg) {
    OnlineConfig clean = cfg;
    sanitize_online_config(clean);

    nlohmann::json root = {
        {"version", 1},
        {"player_name", clean.player_name},
        {"server_address", clean.server_address},
        {"preferred_character", clean.preferred_character},
        {"preferred_color", clean.preferred_color},
        {"use_default_online_rules", clean.use_default_online_rules},
    };
    const std::string text = root.dump(2);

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
        if (auto it = root.find("preferred_character"); it != root.end() && it->is_number_integer()) {
            out_cfg.preferred_character = it->get<int>();
        }
        if (auto it = root.find("preferred_color"); it != root.end() && it->is_number_integer()) {
            out_cfg.preferred_color = it->get<int>();
        }
        if (auto it = root.find("use_default_online_rules"); it != root.end() && it->is_boolean()) {
            out_cfg.use_default_online_rules = it->get<bool>();
        }
        sanitize_online_config(out_cfg);
        return true;
    } catch (...) {
        out_cfg = OnlineConfig::defaults();
        return false;
    }
}

}  // namespace edgecase::app
