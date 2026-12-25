#include "app/audio_config.hpp"

#include <nlohmann/json.hpp>

#include <filesystem>
#include <fstream>
#include <sstream>

namespace edgecase::app {

bool save_audio_config_file(const std::string& path, const AudioSettings& cfg) {
    if (path.empty()) {
        return false;
    }
    AudioSettings clean = cfg;
    sanitize_audio_settings(clean);

    const nlohmann::json root = {
        {"version", 1},
        {"master_muted", clean.master_muted},
        {"master_volume", clean.master_volume},
        {"sfx_volume", clean.sfx_volume},
        {"music_enabled", clean.music_enabled},
        {"music_volume", clean.music_volume},
        {"announcer_enabled", clean.announcer_enabled},
        {"announcer_volume", clean.announcer_volume},
        {"voice_callouts_enabled", clean.voice_callouts_enabled},
    };
    const std::string text = root.dump(2);

    const std::filesystem::path target_p(path);
    if (target_p.has_parent_path()) {
        std::error_code dir_ec{};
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
            std::error_code rm_ec{};
            std::filesystem::remove(tmp_path, rm_ec);
            return false;
        }
    }

    std::error_code ec{};
    std::filesystem::rename(tmp_path, path, ec);
    if (ec) {
        std::error_code rm_ec{};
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

bool load_audio_config_file(const std::string& path, AudioSettings& out_cfg) {
    out_cfg = AudioSettings::defaults();
    if (path.empty()) {
        return false;
    }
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
        if (auto it = root.find("master_muted"); it != root.end() && it->is_boolean()) {
            out_cfg.master_muted = it->get<bool>();
        }
        if (auto it = root.find("master_volume"); it != root.end() && it->is_number()) {
            out_cfg.master_volume = it->get<float>();
        }
        if (auto it = root.find("sfx_volume"); it != root.end() && it->is_number()) {
            out_cfg.sfx_volume = it->get<float>();
        }
        if (auto it = root.find("music_enabled"); it != root.end() && it->is_boolean()) {
            out_cfg.music_enabled = it->get<bool>();
        }
        if (auto it = root.find("music_volume"); it != root.end() && it->is_number()) {
            out_cfg.music_volume = it->get<float>();
        }
        if (auto it = root.find("announcer_enabled"); it != root.end() && it->is_boolean()) {
            out_cfg.announcer_enabled = it->get<bool>();
        }
        if (auto it = root.find("announcer_volume"); it != root.end() && it->is_number()) {
            out_cfg.announcer_volume = it->get<float>();
        }
        if (auto it = root.find("voice_callouts_enabled"); it != root.end() && it->is_boolean()) {
            out_cfg.voice_callouts_enabled = it->get<bool>();
        }
        sanitize_audio_settings(out_cfg);
        return true;
    } catch (...) {
        out_cfg = AudioSettings::defaults();
        return false;
    }
}

}  // namespace edgecase::app
