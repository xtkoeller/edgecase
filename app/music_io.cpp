#include "app/music_io.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace edgecase::app {

namespace {

[[nodiscard]] bool parse_clamped_i64(const nlohmann::json& j, int64_t lo, int64_t hi, int64_t& out) {
    if (j.is_number_unsigned()) {
        const uint64_t uv = j.get<uint64_t>();
        if (hi <= 0) {
            out = hi;
        } else if (uv >= static_cast<uint64_t>(hi)) {
            out = hi;
        } else if (lo > 0 && uv < static_cast<uint64_t>(lo)) {
            out = lo;
        } else {
            out = static_cast<int64_t>(uv);
        }
        return true;
    }
    if (j.is_number_integer()) {
        const int64_t sv = j.get<int64_t>();
        out = std::clamp(sv, lo, hi);
        return true;
    }
    return false;
}

template <std::size_t N>
void load_u8_array(const nlohmann::json& obj, const char* key, std::array<uint8_t, N>& out) {
    auto it = obj.find(key);
    if (it == obj.end() || !it->is_array()) {
        return;
    }
    const std::size_t count = std::min(N, it->size());
    for (std::size_t i = 0u; i < count; ++i) {
        int64_t v = 0;
        if (parse_clamped_i64((*it)[i], 0, 255, v)) {
            out[i] = static_cast<uint8_t>(v);
        }
    }
}

template <std::size_t N>
void load_i8_array(const nlohmann::json& obj, const char* key, std::array<int8_t, N>& out) {
    auto it = obj.find(key);
    if (it == obj.end() || !it->is_array()) {
        return;
    }
    const std::size_t count = std::min(N, it->size());
    for (std::size_t i = 0u; i < count; ++i) {
        int64_t v = 0;
        if (parse_clamped_i64((*it)[i], -128, 127, v)) {
            out[i] = static_cast<int8_t>(v);
        }
    }
}

template <std::size_t N>
void load_f32_array(const nlohmann::json& obj, const char* key, std::array<float, N>& out) {
    auto it = obj.find(key);
    if (it == obj.end() || !it->is_array()) {
        return;
    }
    const std::size_t count = std::min(N, it->size());
    for (std::size_t i = 0u; i < count; ++i) {
        if ((*it)[i].is_number()) {
            out[i] = (*it)[i].get<float>();
        }
    }
}

}  // namespace

bool save_music_track_file(
    const std::string& dir,
    MusicTrackId id,
    const MusicTrackDef& def,
    std::string* out_path) {
    if (dir.empty() || static_cast<std::size_t>(id) >= kMusicTrackCount) {
        return false;
    }
    MusicTrackDef clean = def;
    sanitize_music_track_def(clean);

    const std::filesystem::path target_dir(dir);
    std::error_code ec{};
    std::filesystem::create_directories(target_dir, ec);

    const std::string filename = std::string(music_track_slug(id)) + ".json";
    const std::string full_path = (target_dir / filename).string();

    std::string text{};
    try {
        const nlohmann::json root = {
            {"version", 1},
            {"track_slug", music_track_slug(id)},
            {"name", std::string(clean.name)},
            {"bpm", clean.bpm},
            {"root_midi", static_cast<int>(clean.root_midi)},
            {"scale", static_cast<int>(clean.scale)},
            {"chord_roots", clean.chord_roots},
            {"kick_steps", clean.kick_steps},
            {"snare_steps", clean.snare_steps},
            {"hat_steps", clean.hat_steps},
            {"bass_steps", clean.bass_steps},
            {"pluck_steps", clean.pluck_steps},
            {"arp_steps", clean.arp_steps},
            {"lead_steps", clean.lead_steps},
            {"layer_muted", clean.layer_muted},
            {"layer_gain", clean.layer_gain},
            {"bass_warmth_hz", clean.bass_warmth_hz},
            {"bass_grit_q", clean.bass_grit_q},
            {"pluck_echo_mix", clean.pluck_echo_mix},
        };
        text = root.dump(2);
    } catch (...) {
        return false;
    }

    const std::string tmp_path = full_path + ".tmp";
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

    ec.clear();
    std::filesystem::rename(tmp_path, full_path, ec);
    if (ec) {
        std::error_code rm_ec{};
        std::filesystem::remove(full_path, rm_ec);
        ec.clear();
        std::filesystem::rename(tmp_path, full_path, ec);
        if (ec) {
            std::filesystem::remove(tmp_path, rm_ec);
            return false;
        }
    }
    if (out_path != nullptr) {
        *out_path = full_path;
    }
    return true;
}

bool load_music_track_file(const std::string& path, MusicTrackDef& out_def) {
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
        MusicTrackDef work = out_def;
        if (auto it = root.find("name"); it != root.end() && it->is_string()) {
            const std::string s = it->get<std::string>();
            std::snprintf(work.name, sizeof(work.name), "%s", s.c_str());
        }
        if (auto it = root.find("bpm"); it != root.end() && it->is_number()) {
            work.bpm = it->get<float>();
        }
        if (auto it = root.find("root_midi"); it != root.end()) {
            int64_t v = 0;
            if (parse_clamped_i64(*it, 48, 59, v)) {
                work.root_midi = static_cast<uint8_t>(v);
            }
        }
        if (auto it = root.find("scale"); it != root.end()) {
            int64_t v = 0;
            if (parse_clamped_i64(*it, 0, 1, v)) {
                work.scale = static_cast<MusicScale>(v);
            }
        }
        load_u8_array(root, "chord_roots", work.chord_roots);
        load_u8_array(root, "kick_steps", work.kick_steps);
        load_u8_array(root, "snare_steps", work.snare_steps);
        load_u8_array(root, "hat_steps", work.hat_steps);
        load_i8_array(root, "bass_steps", work.bass_steps);
        load_i8_array(root, "pluck_steps", work.pluck_steps);
        load_i8_array(root, "arp_steps", work.arp_steps);
        load_i8_array(root, "lead_steps", work.lead_steps);
        load_u8_array(root, "layer_muted", work.layer_muted);
        load_f32_array(root, "layer_gain", work.layer_gain);
        if (auto it = root.find("bass_warmth_hz"); it != root.end() && it->is_number()) {
            work.bass_warmth_hz = it->get<float>();
        }
        if (auto it = root.find("bass_grit_q"); it != root.end() && it->is_number()) {
            work.bass_grit_q = it->get<float>();
        }
        if (auto it = root.find("pluck_echo_mix"); it != root.end() && it->is_number()) {
            work.pluck_echo_mix = it->get<float>();
        }
        sanitize_music_track_def(work);
        out_def = work;
        return true;
    } catch (...) {
        return false;
    }
}

void autoload_music_bank(const std::string& dir, MusicBank& bank) {
    if (dir.empty()) {
        return;
    }
    const std::filesystem::path base(dir);
    for (std::size_t i = 0u; i < kMusicTrackCount; ++i) {
        const auto tid = static_cast<MusicTrackId>(i);
        const std::filesystem::path p = base / (std::string(music_track_slug(tid)) + ".json");
        std::error_code ec{};
        if (std::filesystem::exists(p, ec) && !ec) {
            (void)load_music_track_file(p.string(), bank.tracks[i]);
        }
    }
}

}  // namespace edgecase::app
