#include "app/content_io.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

namespace edgecase::app {

namespace {

constexpr std::size_t kMaxContentFileBytes = 1024u * 1024u;
constexpr std::size_t kMaxSlugLength = 32u;
constexpr std::size_t kMaxDisplayNameLength = 48u;

constexpr std::size_t kFirstCustomStageSlot = static_cast<std::size_t>(sim::StageId::Custom1);
constexpr std::size_t kFirstCustomCharacterSlot = static_cast<std::size_t>(sim::CharacterId::Custom1);

[[nodiscard]] double fixed_to_json(sim::Fixed32 f) noexcept {
    // 6 decimal places (< 0.033 Q16.16 raw units) guarantees bit-exact Fixed32 round-trip.
    const double d = static_cast<double>(f.raw) / static_cast<double>(sim::kOneRaw);
    return std::round(d * 1000000.0) / 1000000.0;
}

[[nodiscard]] sim::Fixed32 json_to_fixed(double v, sim::Fixed32 fallback) noexcept {
    if (!std::isfinite(v)) {
        return fallback;
    }
    const double clamped = std::clamp(v, -32000.0, 32000.0);
    const int64_t raw = static_cast<int64_t>(std::llround(clamped * static_cast<double>(sim::kOneRaw)));
    return sim::Fixed32::from_raw(sim::detail::clamp_to_i32(raw));
}

[[nodiscard]] double bam_to_degrees(sim::Angle16 angle) noexcept {
    // 4 decimal places (< 0.01 BAM) guarantees bit-exact Angle16 round-trip.
    const double deg = static_cast<double>(angle) * 360.0 / 65536.0;
    return std::round(deg * 10000.0) / 10000.0;
}

[[nodiscard]] sim::Angle16 degrees_to_bam_double(double deg, sim::Angle16 fallback) noexcept {
    if (!std::isfinite(deg)) {
        return fallback;
    }
    double wrapped = std::fmod(deg, 360.0);
    if (wrapped < 0.0) {
        wrapped += 360.0;
    }
    const int64_t bam = static_cast<int64_t>(std::llround(wrapped * 65536.0 / 360.0));
    return static_cast<sim::Angle16>(static_cast<uint32_t>(bam) & 0xFFFFu);
}

[[nodiscard]] std::string sanitize_display_name(const std::string& raw, const char* fallback) {
    std::string cleaned;
    cleaned.reserve(std::min<std::size_t>(raw.size(), kMaxDisplayNameLength));
    for (char ch : raw) {
        const unsigned char uc = static_cast<unsigned char>(ch);
        if (uc < 0x20u || uc == 0x7Fu) {
            continue;
        }
        cleaned.push_back(ch);
        if (cleaned.size() >= kMaxDisplayNameLength) {
            break;
        }
    }
    const std::size_t first = cleaned.find_first_not_of(" \t");
    if (first == std::string::npos) {
        return std::string(fallback);
    }
    const std::size_t last = cleaned.find_last_not_of(" \t");
    return cleaned.substr(first, last - first + 1u);
}

void read_fixed_field(const nlohmann::json& obj, const char* key, sim::Fixed32& dst) noexcept {
    const auto it = obj.find(key);
    if (it != obj.end() && it->is_number()) {
        dst = json_to_fixed(it->get<double>(), dst);
    }
}

void read_u8_field(const nlohmann::json& obj, const char* key, uint8_t& dst) noexcept {
    const auto it = obj.find(key);
    if (it != obj.end() && it->is_number()) {
        const double v = it->get<double>();
        if (std::isfinite(v)) {
            const int64_t clamped = std::clamp<int64_t>(static_cast<int64_t>(std::llround(v)), 0, 255);
            dst = static_cast<uint8_t>(clamped);
        }
    }
}

void read_u16_field(const nlohmann::json& obj, const char* key, uint16_t& dst) noexcept {
    const auto it = obj.find(key);
    if (it != obj.end() && it->is_number()) {
        const double v = it->get<double>();
        if (std::isfinite(v)) {
            const int64_t clamped = std::clamp<int64_t>(static_cast<int64_t>(std::llround(v)), 0, 65535);
            dst = static_cast<uint16_t>(clamped);
        }
    }
}

void read_bool_u8_field(const nlohmann::json& obj, const char* key, uint8_t& dst) noexcept {
    const auto it = obj.find(key);
    if (it == obj.end()) {
        return;
    }
    if (it->is_boolean()) {
        dst = it->get<bool>() ? 1u : 0u;
    } else if (it->is_number_integer()) {
        dst = (it->get<int64_t>() != 0) ? 1u : 0u;
    }
}

void read_vec3_array(const nlohmann::json& arr, sim::Vec3& dst) noexcept {
    if (!arr.is_array() || arr.size() < 3u) {
        return;
    }
    if (arr[0].is_number()) {
        dst.x = json_to_fixed(arr[0].get<double>(), dst.x);
    }
    if (arr[1].is_number()) {
        dst.y = json_to_fixed(arr[1].get<double>(), dst.y);
    }
    if (arr[2].is_number()) {
        dst.z = json_to_fixed(arr[2].get<double>(), dst.z);
    }
}

[[nodiscard]] nlohmann::json vec3_to_json_array(sim::Vec3 v) {
    return nlohmann::json::array({
        fixed_to_json(v.x),
        fixed_to_json(v.y),
        fixed_to_json(v.z),
    });
}

[[nodiscard]] std::optional<sim::BoneId> parse_bone_id(const std::string& name) noexcept {
    for (std::size_t i = 0; i < sim::kBoneCount; ++i) {
        const auto b = static_cast<sim::BoneId>(i);
        if (name == bone_id_name(b)) {
            return b;
        }
    }
    return std::nullopt;
}

[[nodiscard]] std::optional<sim::AnimStyle> parse_anim_style(const std::string& name) noexcept {
    for (uint8_t i = 0u; i <= static_cast<uint8_t>(sim::AnimStyle::FluxPyro); ++i) {
        const auto s = static_cast<sim::AnimStyle>(i);
        if (name == anim_style_name(s)) {
            return s;
        }
    }
    return std::nullopt;
}

[[nodiscard]] std::optional<sim::MoveBoostMode> parse_move_boost_mode(const std::string& name) noexcept {
    for (uint8_t i = 0u; i <= static_cast<uint8_t>(sim::MoveBoostMode::LungeNoHelpless); ++i) {
        const auto m = static_cast<sim::MoveBoostMode>(i);
        if (name == move_boost_mode_name(m)) {
            return m;
        }
    }
    return std::nullopt;
}

[[nodiscard]] std::optional<sim::SpecialBehavior> parse_special_behavior(const std::string& name) noexcept {
    for (uint8_t i = 0u; i < static_cast<uint8_t>(sim::kSpecialBehaviorCount); ++i) {
        const auto sb = static_cast<sim::SpecialBehavior>(i);
        if (name == special_behavior_name(sb)) {
            return sb;
        }
    }
    return std::nullopt;
}

[[nodiscard]] std::optional<sim::MoveId> parse_move_id(const std::string& name) noexcept {
    for (std::size_t i = 1u; i < sim::kMoveCount; ++i) {
        const auto m = static_cast<sim::MoveId>(i);
        if (name == move_id_key_name(m)) {
            return m;
        }
    }
    return std::nullopt;
}

[[nodiscard]] std::optional<sim::EditableAnimState> parse_editable_anim_state(const std::string& name) noexcept {
    for (std::size_t i = 0u; i < sim::kEditableAnimStateCount; ++i) {
        const auto st = static_cast<sim::EditableAnimState>(i);
        if (name == editable_anim_state_name(st)) {
            return st;
        }
    }
    return std::nullopt;
}

[[nodiscard]] nlohmann::json serialize_anim_clip_json(const sim::AnimClip& clip) {
    nlohmann::json kfs = nlohmann::json::array();
    const std::size_t kfc = std::min<std::size_t>(clip.keyframe_count, sim::kMaxKeyframesPerClip);
    for (std::size_t i = 0; i < kfc; ++i) {
        const sim::AnimKeyframe& kf = clip.keyframes[i];
        nlohmann::json bones_obj = nlohmann::json::object();
        const std::size_t kc = std::min<std::size_t>(kf.key_count, sim::kMaxKeysPerKeyframe);
        for (std::size_t k = 0; k < kc; ++k) {
            const sim::BoneKey& bk = kf.keys[k];
            bones_obj[bone_id_name(bk.bone)] = nlohmann::json{
                {"offset", vec3_to_json_array(bk.offset)},
                {"rot", nlohmann::json::array({
                    bam_to_degrees(bk.rx),
                    bam_to_degrees(bk.ry),
                    bam_to_degrees(bk.rz),
                })},
            };
        }
        kfs.push_back(nlohmann::json{
            {"frame", static_cast<int>(kf.frame)},
            {"ease", nlohmann::json::array({
                static_cast<int>(kf.ease_out.p1x),
                static_cast<int>(kf.ease_out.p1y),
                static_cast<int>(kf.ease_out.p2x),
                static_cast<int>(kf.ease_out.p2y),
            })},
            {"bones", std::move(bones_obj)},
        });
    }
    return nlohmann::json{
        {"loop", clip.loop != 0u},
        {"keyframes", std::move(kfs)},
    };
}

[[nodiscard]] bool deserialize_anim_clip_json(const nlohmann::json& cobj, sim::AnimClip& out_clip) noexcept {
    if (!cobj.is_object()) {
        return false;
    }
    const auto kfit = cobj.find("keyframes");
    if (kfit == cobj.end() || !kfit->is_array() || kfit->empty()) {
        return false;
    }

    sim::AnimClip clip{};
    read_bool_u8_field(cobj, "loop", clip.loop);

    uint8_t out_kfc = 0u;
    for (std::size_t i = 0; i < kfit->size() && out_kfc < sim::kMaxKeyframesPerClip; ++i) {
        const auto& kf_json = (*kfit)[i];
        if (!kf_json.is_object()) {
            continue;
        }
        sim::AnimKeyframe& kf = clip.keyframes[out_kfc++];
        read_u16_field(kf_json, "frame", kf.frame);

        if (const auto eit = kf_json.find("ease"); eit != kf_json.end() && eit->is_array() && eit->size() >= 4u) {
            auto read_i16 = [](const nlohmann::json& v, int16_t fallback) -> int16_t {
                if (!v.is_number()) return fallback;
                const double d = v.get<double>();
                if (!std::isfinite(d)) return fallback;
                return static_cast<int16_t>(std::clamp<int64_t>(static_cast<int64_t>(std::llround(d)), -10000, 10000));
            };
            kf.ease_out.p1x = read_i16((*eit)[0], kf.ease_out.p1x);
            kf.ease_out.p1y = read_i16((*eit)[1], kf.ease_out.p1y);
            kf.ease_out.p2x = read_i16((*eit)[2], kf.ease_out.p2x);
            kf.ease_out.p2y = read_i16((*eit)[3], kf.ease_out.p2y);
        }

        if (const auto bit = kf_json.find("bones"); bit != kf_json.end() && bit->is_object()) {
            uint8_t kcnt = 0u;
            for (auto bi = bit->begin(); bi != bit->end() && kcnt < sim::kMaxKeysPerKeyframe; ++bi) {
                const auto bone = parse_bone_id(bi.key());
                if (!bone.has_value() || !bi.value().is_object()) {
                    continue;
                }
                sim::BoneKey bk{};
                bk.bone = *bone;
                if (const auto oit = bi.value().find("offset"); oit != bi.value().end()) {
                    read_vec3_array(*oit, bk.offset);
                }
                if (const auto rit = bi.value().find("rot"); rit != bi.value().end() && rit->is_array() && rit->size() >= 3u) {
                    if ((*rit)[0].is_number()) {
                        bk.rx = degrees_to_bam_double((*rit)[0].get<double>(), 0u);
                    }
                    if ((*rit)[1].is_number()) {
                        bk.ry = degrees_to_bam_double((*rit)[1].get<double>(), 0u);
                    }
                    if ((*rit)[2].is_number()) {
                        bk.rz = degrees_to_bam_double((*rit)[2].get<double>(), 0u);
                    }
                }
                kf.keys[kcnt++] = bk;
            }
            kf.key_count = kcnt;
        }
    }

    if (out_kfc == 0u) {
        return false;
    }
    clip.keyframe_count = out_kfc;
    sim::sanitize_anim_clip(clip);
    out_clip = clip;
    return true;
}

[[nodiscard]] bool read_bounded_text_file(const std::filesystem::path& path, std::string& out_text) {
    out_text.clear();
    std::error_code ec;
    if (!std::filesystem::is_regular_file(path, ec) || ec) {
        return false;
    }
    const uintmax_t sz = std::filesystem::file_size(path, ec);
    if (ec || sz > kMaxContentFileBytes) {
        return false;
    }
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs.is_open()) {
        return false;
    }
    std::string buf(kMaxContentFileBytes + 1u, '\0');
    ifs.read(buf.data(), static_cast<std::streamsize>(buf.size()));
    const std::streamsize got = ifs.gcount();
    if (got < 0 || static_cast<std::size_t>(got) > kMaxContentFileBytes) {
        return false;
    }
    buf.resize(static_cast<std::size_t>(got));
    out_text = std::move(buf);
    return true;
}

[[nodiscard]] bool write_text_file_atomic(const std::filesystem::path& path, const std::string& text) {
    std::error_code ec;
    const std::filesystem::path parent = path.parent_path();
    if (!parent.empty()) {
        std::filesystem::create_directories(parent, ec);
        if (ec) {
            return false;
        }
    }

    const std::filesystem::path tmp_path = path.string() + ".tmp";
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

    ec.clear();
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

[[nodiscard]] bool has_json_extension_ci(const std::filesystem::path& p) {
    std::string ext = p.extension().string();
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) {
        return static_cast<char>((c >= 'A' && c <= 'Z') ? (c - 'A' + 'a') : c);
    });
    return ext == ".json";
}

}  // namespace

ContentMetadata ContentMetadata::defaults() {
    ContentMetadata meta{};
    meta.character_names = {
        "Vanguard",
        "Striker",
        "Blitz",
        "Zephyr",
        "Titan",
        "Quake",
        "Esper",
        "Civic",
        "Fluxo",
        "Custom 1",
        "Custom 2",
        "Custom 3",
        "Custom 4",
        "Custom 5",
        "Custom 6",
    };
    meta.stage_names = {
        "Arena",
        "Dreamscape",
        "Final Grid",
        "Obsidian Citadel",
        "Starship Cruiser",
        "Neon Overpass",
        "Caldera Forge",
        "Cascade Gorge",
        "Custom Stage 1",
        "Custom Stage 2",
        "Custom Stage 3",
        "Custom Stage 4",
    };
    return meta;
}

const char* bone_id_name(sim::BoneId bone) noexcept {
    switch (bone) {
        case sim::BoneId::Root: return "Root";
        case sim::BoneId::Pelvis: return "Pelvis";
        case sim::BoneId::Spine: return "Spine";
        case sim::BoneId::Chest: return "Chest";
        case sim::BoneId::Neck: return "Neck";
        case sim::BoneId::Head: return "Head";
        case sim::BoneId::ShoulderL: return "ShoulderL";
        case sim::BoneId::ElbowL: return "ElbowL";
        case sim::BoneId::HandL: return "HandL";
        case sim::BoneId::ShoulderR: return "ShoulderR";
        case sim::BoneId::ElbowR: return "ElbowR";
        case sim::BoneId::HandR: return "HandR";
        case sim::BoneId::HipL: return "HipL";
        case sim::BoneId::KneeL: return "KneeL";
        case sim::BoneId::FootL: return "FootL";
        case sim::BoneId::HipR: return "HipR";
        case sim::BoneId::KneeR: return "KneeR";
        case sim::BoneId::FootR: return "FootR";
        case sim::BoneId::Extra: return "Extra";
        case sim::BoneId::Count: break;
    }
    return "Root";
}

const char* anim_style_name(sim::AnimStyle style) noexcept {
    switch (style) {
        case sim::AnimStyle::Balanced: return "Balanced";
        case sim::AnimStyle::Rushdown: return "Rushdown";
        case sim::AnimStyle::Spacie: return "Spacie";
        case sim::AnimStyle::Floaty: return "Floaty";
        case sim::AnimStyle::Heavy: return "Heavy";
        case sim::AnimStyle::Siege: return "Siege";
        case sim::AnimStyle::Psychic: return "Psychic";
        case sim::AnimStyle::Architect: return "Architect";
        case sim::AnimStyle::FluxHydro: return "FluxHydro";
        case sim::AnimStyle::FluxBio: return "FluxBio";
        case sim::AnimStyle::FluxPyro: return "FluxPyro";
    }
    return "Balanced";
}

const char* move_boost_mode_name(sim::MoveBoostMode mode) noexcept {
    switch (mode) {
        case sim::MoveBoostMode::None: return "None";
        case sim::MoveBoostMode::UpSpecialHelpless: return "UpSpecialHelpless";
        case sim::MoveBoostMode::LungeNoHelpless: return "LungeNoHelpless";
    }
    return "None";
}

const char* special_behavior_name(sim::SpecialBehavior behavior) noexcept {
    switch (behavior) {
        case sim::SpecialBehavior::Standard: return "Standard";
        case sim::SpecialBehavior::ChargePunch: return "ChargePunch";
        case sim::SpecialBehavior::SeismicWave: return "SeismicWave";
        case sim::SpecialBehavior::InhaleCopy: return "InhaleCopy";
        case sim::SpecialBehavior::Reflector: return "Reflector";
        case sim::SpecialBehavior::MultiHitRise: return "MultiHitRise";
        case sim::SpecialBehavior::CounterRiposte: return "CounterRiposte";
        case sim::SpecialBehavior::CommandGrabRise: return "CommandGrabRise";
        case sim::SpecialBehavior::SplitDiveKick: return "SplitDiveKick";
        case sim::SpecialBehavior::AimableDashRise: return "AimableDashRise";
        case sim::SpecialBehavior::ArcPlungeWave: return "ArcPlungeWave";
        case sim::SpecialBehavior::MonolithDrop: return "MonolithDrop";
        case sim::SpecialBehavior::HelicopterSpin: return "HelicopterSpin";
        case sim::SpecialBehavior::DrumSlam: return "DrumSlam";
        case sim::SpecialBehavior::ArmoredRise: return "ArmoredRise";
        case sim::SpecialBehavior::CitadelAnchor: return "CitadelAnchor";
        case sim::SpecialBehavior::BlasterChargeOrMelee: return "BlasterChargeOrMelee";
        case sim::SpecialBehavior::PsiFlash: return "PsiFlash";
        case sim::SpecialBehavior::PsiBurn: return "PsiBurn";
        case sim::SpecialBehavior::PsiRocket: return "PsiRocket";
        case sim::SpecialBehavior::PsiMagnet: return "PsiMagnet";
        case sim::SpecialBehavior::PocketVault: return "PocketVault";
        case sim::SpecialBehavior::DroneRocket: return "DroneRocket";
        case sim::SpecialBehavior::BalloonLift: return "BalloonLift";
        case sim::SpecialBehavior::HoloTree: return "HoloTree";
        case sim::SpecialBehavior::PhaseShift: return "PhaseShift";
        case sim::SpecialBehavior::HydroStream: return "HydroStream";
        case sim::SpecialBehavior::HydroSlide: return "HydroSlide";
        case sim::SpecialBehavior::HydroSpiral: return "HydroSpiral";
        case sim::SpecialBehavior::SolarBurst: return "SolarBurst";
        case sim::SpecialBehavior::BioDisc: return "BioDisc";
        case sim::SpecialBehavior::VineTether: return "VineTether";
        case sim::SpecialBehavior::PyroFlame: return "PyroFlame";
        case sim::SpecialBehavior::FlareBlitz: return "FlareBlitz";
        case sim::SpecialBehavior::PyroAscent: return "PyroAscent";
    }
    return "Standard";
}

const char* move_id_key_name(sim::MoveId id) noexcept {
    switch (id) {
        case sim::MoveId::None: return "None";
        case sim::MoveId::Jab: return "Jab";
        case sim::MoveId::ForwardTilt: return "ForwardTilt";
        case sim::MoveId::UpTilt: return "UpTilt";
        case sim::MoveId::DownTilt: return "DownTilt";
        case sim::MoveId::ForwardStrong: return "ForwardStrong";
        case sim::MoveId::UpStrong: return "UpStrong";
        case sim::MoveId::DownStrong: return "DownStrong";
        case sim::MoveId::NeutralAir: return "NeutralAir";
        case sim::MoveId::ForwardAir: return "ForwardAir";
        case sim::MoveId::BackAir: return "BackAir";
        case sim::MoveId::UpAir: return "UpAir";
        case sim::MoveId::DownAir: return "DownAir";
        case sim::MoveId::NeutralSpecial: return "NeutralSpecial";
        case sim::MoveId::UpSpecial: return "UpSpecial";
        case sim::MoveId::DownSpecial: return "DownSpecial";
        case sim::MoveId::LedgeAttack: return "LedgeAttack";
        case sim::MoveId::Grab: return "Grab";
        case sim::MoveId::ForwardThrow: return "ForwardThrow";
        case sim::MoveId::BackThrow: return "BackThrow";
        case sim::MoveId::NeutralSpecialProjectile: return "NeutralSpecialProjectile";
        case sim::MoveId::DashAttack: return "DashAttack";
        case sim::MoveId::SideSpecial: return "SideSpecial";
        case sim::MoveId::UpThrow: return "UpThrow";
        case sim::MoveId::DownThrow: return "DownThrow";
        case sim::MoveId::Count: break;
    }
    return "None";
}

const char* editable_anim_state_name(sim::EditableAnimState state) noexcept {
    switch (state) {
        case sim::EditableAnimState::Idle: return "Idle";
        case sim::EditableAnimState::Walk: return "Walk";
        case sim::EditableAnimState::Run: return "Run";
        case sim::EditableAnimState::Jumpsquat: return "Jumpsquat";
        case sim::EditableAnimState::Jump: return "Jump";
        case sim::EditableAnimState::Fall: return "Fall";
        case sim::EditableAnimState::Landing: return "Landing";
        case sim::EditableAnimState::Crouch: return "Crouch";
        case sim::EditableAnimState::Shield: return "Shield";
        case sim::EditableAnimState::Roll: return "Roll";
        case sim::EditableAnimState::SpotDodge: return "SpotDodge";
        case sim::EditableAnimState::AirDodge: return "AirDodge";
        case sim::EditableAnimState::Hitstun: return "Hitstun";
        case sim::EditableAnimState::LedgeHang: return "LedgeHang";
        case sim::EditableAnimState::Count: break;
    }
    return "Idle";
}

std::string sanitize_content_slug(const std::string& name) {
    std::string out;
    out.reserve(std::min<std::size_t>(name.size(), kMaxSlugLength));
    for (char ch : name) {
        const unsigned char uc = static_cast<unsigned char>(ch);
        if ((uc >= 'a' && uc <= 'z') || (uc >= '0' && uc <= '9') || uc == '_' || uc == '-') {
            out.push_back(static_cast<char>(uc));
        } else if (uc >= 'A' && uc <= 'Z') {
            out.push_back(static_cast<char>(uc - 'A' + 'a'));
        } else if (uc == ' ' || uc == '\t') {
            out.push_back('_');
        }
        if (out.size() >= kMaxSlugLength) {
            break;
        }
    }
    if (out.empty()) {
        return "untitled";
    }
    return out;
}

std::string serialize_stage_json(
    const std::string& name,
    const sim::StageDef& stage,
    int preferred_slot) {
    nlohmann::json root;
    root["version"] = 1;
    root["kind"] = "stage";
    root["name"] = sanitize_display_name(name, "Custom Stage");
    if (preferred_slot >= 0) {
        root["preferred_slot"] = preferred_slot;
    }

    root["floor"] = {
        {"x_min", fixed_to_json(stage.floor_x_min)},
        {"x_max", fixed_to_json(stage.floor_x_max)},
        {"y", fixed_to_json(stage.floor_y)},
        {"bottom_y", fixed_to_json(stage.bottom_y)},
    };

    nlohmann::json plats = nlohmann::json::array();
    const std::size_t pcount = std::min<std::size_t>(stage.platform_count, sim::kMaxPlatforms);
    for (std::size_t i = 0; i < pcount; ++i) {
        const sim::PlatformDef& pl = stage.platforms[i];
        plats.push_back(nlohmann::json{
            {"x_min", fixed_to_json(pl.x_min)},
            {"x_max", fixed_to_json(pl.x_max)},
            {"y", fixed_to_json(pl.y)},
        });
    }
    root["platforms"] = std::move(plats);

    nlohmann::json ledges = nlohmann::json::array();
    const std::size_t lcount = std::min<std::size_t>(stage.ledge_count, sim::kMaxLedges);
    for (std::size_t i = 0; i < lcount; ++i) {
        const sim::LedgeDef& ld = stage.ledges[i];
        ledges.push_back(nlohmann::json{
            {"grab_x", fixed_to_json(ld.grab_pos.x)},
            {"grab_y", fixed_to_json(ld.grab_pos.y)},
            {"stand_x", fixed_to_json(ld.stand_pos.x)},
            {"stand_y", fixed_to_json(ld.stand_pos.y)},
            {"facing", static_cast<int>(ld.facing)},
        });
    }
    root["ledge_count"] = static_cast<int>(lcount);
    root["ledges"] = std::move(ledges);

    if (stage.solid_count > 0u) {
        nlohmann::json solids = nlohmann::json::array();
        const std::size_t scount = std::min<std::size_t>(stage.solid_count, sim::kMaxSolidBlocks);
        for (std::size_t i = 0; i < scount; ++i) {
            const sim::SolidBlockDef& sb = stage.solids[i];
            solids.push_back(nlohmann::json{
                {"x_min", fixed_to_json(sb.x_min)},
                {"x_max", fixed_to_json(sb.x_max)},
                {"top_y_left", fixed_to_json(sb.top_y_left)},
                {"top_y_right", fixed_to_json(sb.top_y_right)},
                {"bottom_y", fixed_to_json(sb.bottom_y)},
                {"style_hint", static_cast<int>(sb.style_hint)},
            });
        }
        root["solids"] = std::move(solids);
    }

    if (stage.hazard_count > 0u) {
        nlohmann::json hazards = nlohmann::json::array();
        const std::size_t hcount = std::min<std::size_t>(stage.hazard_count, sim::kMaxStageHazards);
        for (std::size_t i = 0; i < hcount; ++i) {
            const sim::StageHazardDef& hz = stage.hazards[i];
            const double ang_deg = static_cast<double>(hz.launch_angle) * (360.0 / 65536.0);
            hazards.push_back(nlohmann::json{
                {"kind", static_cast<int>(hz.kind)},
                {"dir_x", static_cast<int>(hz.dir_x)},
                {"unblockable", hz.unblockable != 0u},
                {"x_min", fixed_to_json(hz.x_min)},
                {"x_max", fixed_to_json(hz.x_max)},
                {"y_min", fixed_to_json(hz.y_min)},
                {"y_max", fixed_to_json(hz.y_max)},
                {"period_frames", static_cast<int>(hz.period_frames)},
                {"warning_frames", static_cast<int>(hz.warning_frames)},
                {"active_frames", static_cast<int>(hz.active_frames)},
                {"phase_offset", static_cast<int>(hz.phase_offset)},
                {"damage", fixed_to_json(hz.damage)},
                {"kb_base", fixed_to_json(hz.kb_base)},
                {"kb_scaling", fixed_to_json(hz.kb_scaling)},
                {"launch_angle_deg", std::round(ang_deg * 1000.0) / 1000.0},
                {"push_x", fixed_to_json(hz.push_x)},
                {"push_y", fixed_to_json(hz.push_y)},
            });
        }
        root["hazards"] = std::move(hazards);
    }

    root["blast_zones"] = {
        {"x_min", fixed_to_json(stage.blast_x_min)},
        {"x_max", fixed_to_json(stage.blast_x_max)},
        {"y_min", fixed_to_json(stage.blast_y_min)},
        {"y_max", fixed_to_json(stage.blast_y_max)},
    };

    root["respawn_pos"] = {
        {"x", fixed_to_json(stage.respawn_pos.x)},
        {"y", fixed_to_json(stage.respawn_pos.y)},
    };

    return root.dump(2);
}

bool deserialize_stage_json(
    const std::string& json_text,
    std::string& out_name,
    sim::StageDef& out_stage,
    int& out_preferred_slot) {
    out_name = "Custom Stage";
    out_stage = sim::get_stage_def(sim::StageId::Arena);
    out_preferred_slot = -1;

    try {
        const nlohmann::json root = nlohmann::json::parse(json_text, nullptr, false);
        if (root.is_discarded() || !root.is_object()) {
            return false;
        }
        if (const auto kit = root.find("kind"); kit != root.end()) {
            if (!kit->is_string() || kit->get<std::string>() != "stage") {
                return false;
            }
        }
        const auto floor_req = root.find("floor");
        if (floor_req == root.end() || !floor_req->is_object()) {
            return false;
        }

        sim::StageDef result = sim::get_stage_def(sim::StageId::Arena);
        std::string parsed_name = "Custom Stage";
        int parsed_slot = -1;

        if (const auto it = root.find("name"); it != root.end() && it->is_string()) {
            parsed_name = sanitize_display_name(it->get<std::string>(), "Custom Stage");
        }
        if (const auto it = root.find("preferred_slot"); it != root.end() && it->is_number_integer()) {
            const int64_t sl = it->get<int64_t>();
            if (sl >= 0 && sl < static_cast<int64_t>(sim::kStageCount)) {
                parsed_slot = static_cast<int>(sl);
            }
        }

        if (const auto it = root.find("floor"); it != root.end() && it->is_object()) {
            read_fixed_field(*it, "x_min", result.floor_x_min);
            read_fixed_field(*it, "x_max", result.floor_x_max);
            read_fixed_field(*it, "y", result.floor_y);
            read_fixed_field(*it, "bottom_y", result.bottom_y);
        }

        if (const auto it = root.find("platforms"); it != root.end() && it->is_array()) {
            const std::size_t n = std::min<std::size_t>(it->size(), sim::kMaxPlatforms);
            result.platform_count = static_cast<uint8_t>(n);
            for (std::size_t i = 0; i < n; ++i) {
                const auto& pl = (*it)[i];
                if (!pl.is_object()) {
                    continue;
                }
                read_fixed_field(pl, "x_min", result.platforms[i].x_min);
                read_fixed_field(pl, "x_max", result.platforms[i].x_max);
                read_fixed_field(pl, "y", result.platforms[i].y);
            }
        }

        if (const auto it = root.find("solids"); it != root.end() && it->is_array()) {
            const std::size_t n = std::min<std::size_t>(it->size(), sim::kMaxSolidBlocks);
            result.solid_count = static_cast<uint8_t>(n);
            for (std::size_t i = 0; i < n; ++i) {
                const auto& sb = (*it)[i];
                if (!sb.is_object()) {
                    continue;
                }
                read_fixed_field(sb, "x_min", result.solids[i].x_min);
                read_fixed_field(sb, "x_max", result.solids[i].x_max);
                read_fixed_field(sb, "top_y_left", result.solids[i].top_y_left);
                read_fixed_field(sb, "top_y_right", result.solids[i].top_y_right);
                read_fixed_field(sb, "bottom_y", result.solids[i].bottom_y);
                read_u8_field(sb, "style_hint", result.solids[i].style_hint);
            }
        } else {
            result.solid_count = 0u;
        }

        if (const auto it = root.find("ledges"); it != root.end() && it->is_array()) {
            const std::size_t n = std::min<std::size_t>(it->size(), sim::kMaxLedges);
            result.ledge_count = static_cast<uint8_t>(n);
            for (std::size_t i = 0; i < n; ++i) {
                const auto& ld = (*it)[i];
                if (!ld.is_object()) {
                    continue;
                }
                read_fixed_field(ld, "grab_x", result.ledges[i].grab_pos.x);
                read_fixed_field(ld, "grab_y", result.ledges[i].grab_pos.y);
                read_fixed_field(ld, "stand_x", result.ledges[i].stand_pos.x);
                read_fixed_field(ld, "stand_y", result.ledges[i].stand_pos.y);
                if (const auto fit = ld.find("facing"); fit != ld.end() && fit->is_number_integer()) {
                    result.ledges[i].facing = (fit->get<int64_t>() < 0)
                        ? static_cast<int8_t>(-1)
                        : static_cast<int8_t>(1);
                }
            }
        }
        if (const auto it = root.find("ledge_count"); it != root.end() && it->is_number_integer()) {
            const int64_t lc = std::clamp<int64_t>(it->get<int64_t>(), 0, static_cast<int64_t>(sim::kMaxLedges));
            result.ledge_count = static_cast<uint8_t>(lc);
        }

        if (const auto it = root.find("hazards"); it != root.end() && it->is_array()) {
            const std::size_t n = std::min<std::size_t>(it->size(), sim::kMaxStageHazards);
            result.hazard_count = static_cast<uint8_t>(n);
            for (std::size_t i = 0; i < n; ++i) {
                const auto& hz = (*it)[i];
                if (!hz.is_object()) {
                    continue;
                }
                sim::StageHazardDef& dst = result.hazards[i];
                dst = sim::StageHazardDef{};
                uint8_t kind_u8 = 0u;
                read_u8_field(hz, "kind", kind_u8);
                if (kind_u8 <= static_cast<uint8_t>(sim::HazardKind::ThrusterBlast)) {
                    dst.kind = static_cast<sim::HazardKind>(kind_u8);
                }
                if (const auto dit = hz.find("dir_x"); dit != hz.end() && dit->is_number_integer()) {
                    dst.dir_x = (dit->get<int64_t>() < 0) ? static_cast<int8_t>(-1) : static_cast<int8_t>(1);
                }
                read_bool_u8_field(hz, "unblockable", dst.unblockable);
                read_fixed_field(hz, "x_min", dst.x_min);
                read_fixed_field(hz, "x_max", dst.x_max);
                read_fixed_field(hz, "y_min", dst.y_min);
                read_fixed_field(hz, "y_max", dst.y_max);
                read_u16_field(hz, "period_frames", dst.period_frames);
                read_u16_field(hz, "warning_frames", dst.warning_frames);
                read_u16_field(hz, "active_frames", dst.active_frames);
                read_u16_field(hz, "phase_offset", dst.phase_offset);
                read_fixed_field(hz, "damage", dst.damage);
                read_fixed_field(hz, "kb_base", dst.kb_base);
                read_fixed_field(hz, "kb_scaling", dst.kb_scaling);
                if (const auto ait = hz.find("launch_angle_deg"); ait != hz.end() && ait->is_number()) {
                    dst.launch_angle = degrees_to_bam_double(ait->get<double>(), dst.launch_angle);
                }
                read_fixed_field(hz, "push_x", dst.push_x);
                read_fixed_field(hz, "push_y", dst.push_y);
            }
        } else {
            result.hazard_count = 0u;
        }

        if (const auto it = root.find("blast_zones"); it != root.end() && it->is_object()) {
            read_fixed_field(*it, "x_min", result.blast_x_min);
            read_fixed_field(*it, "x_max", result.blast_x_max);
            read_fixed_field(*it, "y_min", result.blast_y_min);
            read_fixed_field(*it, "y_max", result.blast_y_max);
        }

        if (const auto it = root.find("respawn_pos"); it != root.end() && it->is_object()) {
            read_fixed_field(*it, "x", result.respawn_pos.x);
            read_fixed_field(*it, "y", result.respawn_pos.y);
        }

        sim::sanitize_stage_def(result);
        out_name = std::move(parsed_name);
        out_stage = result;
        out_preferred_slot = parsed_slot;
        return true;
    } catch (...) {
        out_name = "Custom Stage";
        out_stage = sim::get_stage_def(sim::StageId::Arena);
        out_preferred_slot = -1;
        return false;
    }
}

std::string serialize_character_json(
    const std::string& name,
    const sim::CharacterDef& ch,
    int preferred_slot,
    const sim::CharacterAnimOverrides* anims) {
    nlohmann::json root;
    root["version"] = 1;
    root["kind"] = "character";
    root["name"] = sanitize_display_name(name, "Custom Fighter");
    if (preferred_slot >= 0) {
        root["preferred_slot"] = preferred_slot;
    }
    root["anim_style"] = anim_style_name(ch.anim_style);

    root["attributes"] = {
        {"weight_factor", fixed_to_json(ch.weight_factor)},
        {"gravity", fixed_to_json(ch.gravity)},
        {"max_fall_speed", fixed_to_json(ch.max_fall_speed)},
        {"fast_fall_speed", fixed_to_json(ch.fast_fall_speed)},
        {"walk_speed", fixed_to_json(ch.walk_speed)},
        {"run_speed", fixed_to_json(ch.run_speed)},
        {"ground_accel", fixed_to_json(ch.ground_accel)},
        {"ground_friction", fixed_to_json(ch.ground_friction)},
        {"air_speed", fixed_to_json(ch.air_speed)},
        {"air_accel", fixed_to_json(ch.air_accel)},
        {"air_friction", fixed_to_json(ch.air_friction)},
        {"full_hop_vel", fixed_to_json(ch.full_hop_vel)},
        {"short_hop_vel", fixed_to_json(ch.short_hop_vel)},
        {"double_jump_vel", fixed_to_json(ch.double_jump_vel)},
        {"ecb_half_width", fixed_to_json(ch.ecb_half_width)},
        {"ecb_height", fixed_to_json(ch.ecb_height)},
        {"ledge_grab_offset_x", fixed_to_json(ch.ledge_grab_offset_x)},
        {"ledge_grab_offset_y", fixed_to_json(ch.ledge_grab_offset_y)},
        {"ledge_grab_half_w", fixed_to_json(ch.ledge_grab_half_w)},
        {"ledge_grab_half_h", fixed_to_json(ch.ledge_grab_half_h)},
        {"max_jumps", static_cast<int>(ch.max_jumps)},
        {"jumpsquat_frames", static_cast<int>(ch.jumpsquat_frames)},
    };

    nlohmann::json rest = nlohmann::json::object();
    for (std::size_t b = 0; b < sim::kBoneCount; ++b) {
        const auto bone = static_cast<sim::BoneId>(b);
        rest[bone_id_name(bone)] = vec3_to_json_array(ch.rest_offsets[b]);
    }
    root["rest_offsets"] = std::move(rest);

    nlohmann::json hurts = nlohmann::json::array();
    for (std::size_t h = 0; h < sim::kMaxHurtboxes; ++h) {
        const sim::HurtboxDef& hb = ch.hurtboxes[h];
        hurts.push_back(nlohmann::json{
            {"bone", bone_id_name(hb.bone)},
            {"offset", vec3_to_json_array(hb.local_offset)},
            {"radius", fixed_to_json(hb.radius)},
        });
    }
    root["hurtboxes"] = std::move(hurts);

    nlohmann::json moves_obj = nlohmann::json::object();
    for (std::size_t idx = 1u; idx < sim::kMoveCount; ++idx) {
        const sim::MoveDef& m = ch.moves[idx];
        nlohmann::json hbs = nlohmann::json::array();
        const std::size_t hcount = std::min<std::size_t>(m.hitbox_count, sim::kMaxHitboxesPerMove);
        for (std::size_t h = 0; h < hcount; ++h) {
            const sim::HitboxDef& hb = m.hitboxes[h];
            hbs.push_back(nlohmann::json{
                {"bone", bone_id_name(hb.bone)},
                {"offset", vec3_to_json_array(hb.local_offset)},
                {"radius", fixed_to_json(hb.radius)},
                {"start_frame", static_cast<int>(hb.start_frame)},
                {"end_frame", static_cast<int>(hb.end_frame)},
                {"damage", fixed_to_json(hb.damage)},
                {"kb_base", fixed_to_json(hb.kb_base)},
                {"kb_scaling", fixed_to_json(hb.kb_scaling)},
                {"launch_angle_deg", bam_to_degrees(hb.launch_angle)},
                {"priority", static_cast<int>(hb.priority)},
                {"is_grab", hb.is_grab != 0u},
                {"unblockable", hb.unblockable != 0u},
            });
        }

        moves_obj[move_id_key_name(static_cast<sim::MoveId>(idx))] = nlohmann::json{
            {"total_frames", static_cast<int>(m.total_frames)},
            {"landing_lag_frames", static_cast<int>(m.landing_lag_frames)},
            {"is_aerial", m.is_aerial != 0u},
            {"spawns_projectile", m.spawns_projectile != 0u},
            {"projectile_spawn_frame", static_cast<int>(m.projectile_spawn_frame)},
            {"proj_speed", fixed_to_json(m.proj_speed)},
            {"proj_lifetime", static_cast<int>(m.proj_lifetime)},
            {"boost_mode", move_boost_mode_name(m.boost_mode)},
            {"boost_frame", static_cast<int>(m.boost_frame)},
            {"special_behavior", special_behavior_name(m.special_behavior)},
            {"boost_vel_x", fixed_to_json(m.boost_vel_x)},
            {"boost_vel_y", fixed_to_json(m.boost_vel_y)},
            {"hitboxes", std::move(hbs)},
        };
    }
    root["moves"] = std::move(moves_obj);

    if (anims != nullptr) {
        nlohmann::json anim_moves = nlohmann::json::object();
        for (std::size_t idx = 1u; idx < sim::kMoveCount; ++idx) {
            if (anims->moves[idx].has_override != 0u) {
                anim_moves[move_id_key_name(static_cast<sim::MoveId>(idx))] =
                    serialize_anim_clip_json(anims->moves[idx].clip);
            }
        }
        nlohmann::json anim_states = nlohmann::json::object();
        for (std::size_t idx = 0u; idx < sim::kEditableAnimStateCount; ++idx) {
            if (anims->states[idx].has_override != 0u) {
                anim_states[editable_anim_state_name(static_cast<sim::EditableAnimState>(idx))] =
                    serialize_anim_clip_json(anims->states[idx].clip);
            }
        }
        if (!anim_moves.empty() || !anim_states.empty()) {
            nlohmann::json anims_root = nlohmann::json::object();
            if (!anim_moves.empty()) {
                anims_root["moves"] = std::move(anim_moves);
            }
            if (!anim_states.empty()) {
                anims_root["states"] = std::move(anim_states);
            }
            root["animations"] = std::move(anims_root);
        }
    }

    return root.dump(2);
}

bool deserialize_character_json(
    const std::string& json_text,
    std::string& out_name,
    sim::CharacterDef& out_ch,
    int& out_preferred_slot,
    sim::CharacterAnimOverrides* out_anims) {
    out_name = "Custom Fighter";
    out_ch = sim::get_character_def(sim::CharacterId::Base);
    out_preferred_slot = -1;
    if (out_anims != nullptr) {
        *out_anims = sim::CharacterAnimOverrides{};
    }

    try {
        const nlohmann::json root = nlohmann::json::parse(json_text, nullptr, false);
        if (root.is_discarded() || !root.is_object()) {
            return false;
        }
        if (const auto kit = root.find("kind"); kit != root.end()) {
            if (!kit->is_string() || kit->get<std::string>() != "character") {
                return false;
            }
        }
        const auto attr_req = root.find("attributes");
        const auto moves_req = root.find("moves");
        const bool has_char_domain =
            (attr_req != root.end() && attr_req->is_object()) ||
            (moves_req != root.end() && moves_req->is_object());
        if (!has_char_domain) {
            return false;
        }

        sim::CharacterDef result = sim::get_character_def(sim::CharacterId::Base);
        std::string parsed_name = "Custom Fighter";
        int parsed_slot = -1;

        if (const auto it = root.find("name"); it != root.end() && it->is_string()) {
            parsed_name = sanitize_display_name(it->get<std::string>(), "Custom Fighter");
        }
        if (const auto it = root.find("preferred_slot"); it != root.end() && it->is_number_integer()) {
            const int64_t sl = it->get<int64_t>();
            if (sl >= 0 && sl < static_cast<int64_t>(sim::kCharacterCount)) {
                parsed_slot = static_cast<int>(sl);
            }
        }
        if (const auto it = root.find("anim_style"); it != root.end() && it->is_string()) {
            if (const auto style = parse_anim_style(it->get<std::string>()); style.has_value()) {
                result.anim_style = *style;
            }
        }

        if (const auto it = root.find("attributes"); it != root.end() && it->is_object()) {
            read_fixed_field(*it, "weight_factor", result.weight_factor);
            read_fixed_field(*it, "gravity", result.gravity);
            read_fixed_field(*it, "max_fall_speed", result.max_fall_speed);
            read_fixed_field(*it, "fast_fall_speed", result.fast_fall_speed);
            read_fixed_field(*it, "walk_speed", result.walk_speed);
            read_fixed_field(*it, "run_speed", result.run_speed);
            read_fixed_field(*it, "ground_accel", result.ground_accel);
            read_fixed_field(*it, "ground_friction", result.ground_friction);
            read_fixed_field(*it, "air_speed", result.air_speed);
            read_fixed_field(*it, "air_accel", result.air_accel);
            read_fixed_field(*it, "air_friction", result.air_friction);
            read_fixed_field(*it, "full_hop_vel", result.full_hop_vel);
            read_fixed_field(*it, "short_hop_vel", result.short_hop_vel);
            read_fixed_field(*it, "double_jump_vel", result.double_jump_vel);
            read_fixed_field(*it, "ecb_half_width", result.ecb_half_width);
            read_fixed_field(*it, "ecb_height", result.ecb_height);
            read_fixed_field(*it, "ledge_grab_offset_x", result.ledge_grab_offset_x);
            read_fixed_field(*it, "ledge_grab_offset_y", result.ledge_grab_offset_y);
            read_fixed_field(*it, "ledge_grab_half_w", result.ledge_grab_half_w);
            read_fixed_field(*it, "ledge_grab_half_h", result.ledge_grab_half_h);
            read_u8_field(*it, "max_jumps", result.max_jumps);
            read_u8_field(*it, "jumpsquat_frames", result.jumpsquat_frames);
        }

        if (const auto it = root.find("rest_offsets"); it != root.end() && it->is_object()) {
            for (auto bit = it->begin(); bit != it->end(); ++bit) {
                const auto bone = parse_bone_id(bit.key());
                if (bone.has_value()) {
                    read_vec3_array(bit.value(), result.rest_offsets[static_cast<std::size_t>(*bone)]);
                }
            }
        }

        if (const auto it = root.find("hurtboxes"); it != root.end() && it->is_array()) {
            const std::size_t n = std::min<std::size_t>(it->size(), sim::kMaxHurtboxes);
            for (std::size_t h = 0; h < n; ++h) {
                const auto& hb = (*it)[h];
                if (!hb.is_object()) {
                    continue;
                }
                if (const auto bit = hb.find("bone"); bit != hb.end() && bit->is_string()) {
                    if (const auto b = parse_bone_id(bit->get<std::string>()); b.has_value()) {
                        result.hurtboxes[h].bone = *b;
                    }
                }
                if (const auto oit = hb.find("offset"); oit != hb.end()) {
                    read_vec3_array(*oit, result.hurtboxes[h].local_offset);
                }
                read_fixed_field(hb, "radius", result.hurtboxes[h].radius);
            }
        }

        if (const auto it = root.find("moves"); it != root.end() && it->is_object()) {
            for (auto mit = it->begin(); mit != it->end(); ++mit) {
                const auto mid = parse_move_id(mit.key());
                if (!mid.has_value() || !mit.value().is_object()) {
                    continue;
                }
                const auto& mobj = mit.value();
                sim::MoveDef& m = result.moves[static_cast<std::size_t>(*mid)];
                m.id = *mid;

                read_u16_field(mobj, "total_frames", m.total_frames);
                read_u16_field(mobj, "landing_lag_frames", m.landing_lag_frames);
                read_bool_u8_field(mobj, "is_aerial", m.is_aerial);
                read_bool_u8_field(mobj, "spawns_projectile", m.spawns_projectile);
                read_u8_field(mobj, "projectile_spawn_frame", m.projectile_spawn_frame);
                read_fixed_field(mobj, "proj_speed", m.proj_speed);
                read_u16_field(mobj, "proj_lifetime", m.proj_lifetime);
                if (const auto bmit = mobj.find("boost_mode"); bmit != mobj.end() && bmit->is_string()) {
                    if (const auto bm = parse_move_boost_mode(bmit->get<std::string>()); bm.has_value()) {
                        m.boost_mode = *bm;
                    }
                }
                read_u8_field(mobj, "boost_frame", m.boost_frame);
                if (const auto sbit = mobj.find("special_behavior"); sbit != mobj.end() && sbit->is_string()) {
                    if (const auto sb = parse_special_behavior(sbit->get<std::string>()); sb.has_value()) {
                        m.special_behavior = *sb;
                    } else {
                        m.special_behavior = sim::SpecialBehavior::Standard;
                    }
                } else {
                    m.special_behavior = sim::SpecialBehavior::Standard;
                }
                read_fixed_field(mobj, "boost_vel_x", m.boost_vel_x);
                read_fixed_field(mobj, "boost_vel_y", m.boost_vel_y);

                if (const auto hbit = mobj.find("hitboxes"); hbit != mobj.end() && hbit->is_array()) {
                    const std::size_t hcount = std::min<std::size_t>(hbit->size(), sim::kMaxHitboxesPerMove);
                    m.hitbox_count = static_cast<uint8_t>(hcount);
                    for (std::size_t h = 0; h < hcount; ++h) {
                        const auto& hobj = (*hbit)[h];
                        if (!hobj.is_object()) {
                            continue;
                        }
                        sim::HitboxDef& hb = m.hitboxes[h];
                        if (const auto bit = hobj.find("bone"); bit != hobj.end() && bit->is_string()) {
                            if (const auto b = parse_bone_id(bit->get<std::string>()); b.has_value()) {
                                hb.bone = *b;
                            }
                        }
                        if (const auto oit = hobj.find("offset"); oit != hobj.end()) {
                            read_vec3_array(*oit, hb.local_offset);
                        }
                        read_fixed_field(hobj, "radius", hb.radius);
                        read_u16_field(hobj, "start_frame", hb.start_frame);
                        read_u16_field(hobj, "end_frame", hb.end_frame);
                        read_fixed_field(hobj, "damage", hb.damage);
                        read_fixed_field(hobj, "kb_base", hb.kb_base);
                        read_fixed_field(hobj, "kb_scaling", hb.kb_scaling);
                        if (const auto ait = hobj.find("launch_angle_deg"); ait != hobj.end() && ait->is_number()) {
                            hb.launch_angle = degrees_to_bam_double(ait->get<double>(), hb.launch_angle);
                        }
                        read_u8_field(hobj, "priority", hb.priority);
                        read_bool_u8_field(hobj, "is_grab", hb.is_grab);
                        read_bool_u8_field(hobj, "unblockable", hb.unblockable);
                    }
                }
            }
        }

        if (out_anims != nullptr) {
            if (const auto ait = root.find("animations"); ait != root.end() && ait->is_object()) {
                if (const auto mit = ait->find("moves"); mit != ait->end() && mit->is_object()) {
                    for (auto it = mit->begin(); it != mit->end(); ++it) {
                        const auto mid = parse_move_id(it.key());
                        if (!mid.has_value()) {
                            continue;
                        }
                        sim::AnimClip parsed{};
                        if (deserialize_anim_clip_json(it.value(), parsed)) {
                            auto& slot = out_anims->moves[static_cast<std::size_t>(*mid)];
                            slot.has_override = 1u;
                            slot.clip = parsed;
                        }
                    }
                }
                if (const auto sit = ait->find("states"); sit != ait->end() && sit->is_object()) {
                    for (auto it = sit->begin(); it != sit->end(); ++it) {
                        const auto st = parse_editable_anim_state(it.key());
                        if (!st.has_value()) {
                            continue;
                        }
                        sim::AnimClip parsed{};
                        if (deserialize_anim_clip_json(it.value(), parsed)) {
                            auto& slot = out_anims->states[static_cast<std::size_t>(*st)];
                            slot.has_override = 1u;
                            slot.clip = parsed;
                        }
                    }
                }
            }
        }

        sim::sanitize_character_def(result);
        out_name = std::move(parsed_name);
        out_ch = result;
        out_preferred_slot = parsed_slot;
        return true;
    } catch (...) {
        out_name = "Custom Fighter";
        out_ch = sim::get_character_def(sim::CharacterId::Base);
        out_preferred_slot = -1;
        if (out_anims != nullptr) {
            *out_anims = sim::CharacterAnimOverrides{};
        }
        return false;
    }
}

bool save_stage_file(
    const std::string& dir,
    const std::string& name,
    const sim::StageDef& stage,
    int preferred_slot,
    std::string* out_path) {
    const std::string slug = sanitize_content_slug(name);
    const std::filesystem::path file_path = std::filesystem::path(dir) / (slug + ".json");
    const std::string text = serialize_stage_json(name, stage, preferred_slot);
    if (!write_text_file_atomic(file_path, text)) {
        return false;
    }
    if (out_path != nullptr) {
        *out_path = file_path.generic_string();
    }
    return true;
}

bool load_stage_file(
    const std::string& path,
    std::string& out_name,
    sim::StageDef& out_stage,
    int& out_preferred_slot) {
    out_name = "Custom Stage";
    out_stage = sim::get_stage_def(sim::StageId::Arena);
    out_preferred_slot = -1;

    std::string text;
    if (!read_bounded_text_file(std::filesystem::path(path), text)) {
        return false;
    }
    return deserialize_stage_json(text, out_name, out_stage, out_preferred_slot);
}

bool save_character_file(
    const std::string& dir,
    const std::string& name,
    const sim::CharacterDef& ch,
    int preferred_slot,
    std::string* out_path,
    const sim::CharacterAnimOverrides* anims) {
    const std::string slug = sanitize_content_slug(name);
    const std::filesystem::path file_path = std::filesystem::path(dir) / (slug + ".json");
    const std::string text = serialize_character_json(name, ch, preferred_slot, anims);
    if (!write_text_file_atomic(file_path, text)) {
        return false;
    }
    if (out_path != nullptr) {
        *out_path = file_path.generic_string();
    }
    return true;
}

bool load_character_file(
    const std::string& path,
    std::string& out_name,
    sim::CharacterDef& out_ch,
    int& out_preferred_slot,
    sim::CharacterAnimOverrides* out_anims) {
    out_name = "Custom Fighter";
    out_ch = sim::get_character_def(sim::CharacterId::Base);
    out_preferred_slot = -1;
    if (out_anims != nullptr) {
        *out_anims = sim::CharacterAnimOverrides{};
    }

    std::string text;
    if (!read_bounded_text_file(std::filesystem::path(path), text)) {
        return false;
    }
    return deserialize_character_json(text, out_name, out_ch, out_preferred_slot, out_anims);
}

std::vector<std::string> list_json_files(const std::string& dir) {
    std::vector<std::string> files;
    std::error_code ec;
    const std::filesystem::path dir_path(dir);
    if (!std::filesystem::exists(dir_path, ec) || !std::filesystem::is_directory(dir_path, ec)) {
        return files;
    }
    for (const auto& entry : std::filesystem::directory_iterator(dir_path, ec)) {
        if (ec) {
            break;
        }
        std::error_code f_ec;
        if (!entry.is_regular_file(f_ec) || f_ec) {
            continue;
        }
        if (has_json_extension_ci(entry.path())) {
            files.push_back(entry.path().filename().string());
        }
    }
    std::sort(files.begin(), files.end());
    return files;
}

void autoload_custom_content(
    const std::string& data_root,
    sim::SimRules& rules,
    ContentMetadata& meta,
    sim::AnimBank* anim_bank) {
    const std::filesystem::path root(data_root);

    // 1. Auto-load stages: Pass 1 honors explicit preferred_slot [0..kStageCount-1]; Pass 2 spills into custom slots.
    {
        struct LoadedStage {
            std::string name;
            sim::StageDef def{};
            int preferred_slot{-1};
            bool placed{false};
        };

        const std::filesystem::path stages_dir = root / "stages";
        const std::vector<std::string> files = list_json_files(stages_dir.string());
        std::vector<LoadedStage> loaded;
        loaded.reserve(files.size());
        for (const std::string& fname : files) {
            LoadedStage item{};
            if (load_stage_file((stages_dir / fname).string(), item.name, item.def, item.preferred_slot)) {
                loaded.push_back(std::move(item));
            }
        }

        std::array<bool, sim::kStageCount> used{};
        for (auto& item : loaded) {
            if (item.preferred_slot >= 0 &&
                item.preferred_slot < static_cast<int>(sim::kStageCount)) {
                const std::size_t slot = static_cast<std::size_t>(item.preferred_slot);
                if (!used[slot]) {
                    rules.stages[slot] = item.def;
                    meta.stage_names[slot] = item.name;
                    used[slot] = true;
                    item.placed = true;
                }
            }
        }
        for (auto& item : loaded) {
            if (item.placed) {
                continue;
            }
            for (std::size_t slot = kFirstCustomStageSlot; slot < sim::kStageCount; ++slot) {
                if (!used[slot]) {
                    rules.stages[slot] = item.def;
                    meta.stage_names[slot] = item.name;
                    used[slot] = true;
                    item.placed = true;
                    break;
                }
            }
        }
    }

    // 2. Auto-load characters (+ animations): protect built-in slots [0..7];
    //    Pass 1 honors explicit preferred_slot [Custom1..kCharacterCount-1]; Pass 2 spills all others into custom slots.
    {
        struct LoadedChar {
            std::string name;
            sim::CharacterDef def{};
            std::unique_ptr<sim::CharacterAnimOverrides> anims{};
            int preferred_slot{-1};
            bool placed{false};
        };

        const std::filesystem::path chars_dir = root / "characters";
        const std::vector<std::string> files = list_json_files(chars_dir.string());
        std::vector<LoadedChar> loaded;
        loaded.reserve(files.size());
        for (const std::string& fname : files) {
            LoadedChar item{};
            if (anim_bank != nullptr) {
                item.anims = std::make_unique<sim::CharacterAnimOverrides>();
            }
            if (load_character_file(
                    (chars_dir / fname).string(), item.name, item.def, item.preferred_slot, item.anims.get())) {
                loaded.push_back(std::move(item));
            }
        }

        std::array<bool, sim::kCharacterCount> used{};
        for (auto& item : loaded) {
            if (item.preferred_slot >= static_cast<int>(kFirstCustomCharacterSlot) &&
                item.preferred_slot < static_cast<int>(sim::kCharacterCount)) {
                const std::size_t slot = static_cast<std::size_t>(item.preferred_slot);
                if (!used[slot]) {
                    rules.characters[slot] = item.def;
                    meta.character_names[slot] = item.name;
                    if (anim_bank != nullptr && item.anims != nullptr) {
                        anim_bank->characters[slot] = *item.anims;
                    }
                    used[slot] = true;
                    item.placed = true;
                }
            }
        }
        for (auto& item : loaded) {
            if (item.placed) {
                continue;
            }
            for (std::size_t slot = kFirstCustomCharacterSlot; slot < sim::kCharacterCount; ++slot) {
                if (!used[slot]) {
                    rules.characters[slot] = item.def;
                    meta.character_names[slot] = item.name;
                    if (anim_bank != nullptr && item.anims != nullptr) {
                        anim_bank->characters[slot] = *item.anims;
                    }
                    used[slot] = true;
                    item.placed = true;
                    break;
                }
            }
        }
    }
}

std::string format_anim_clip_cpp(
    const std::string& label,
    const sim::AnimClip& clip) {
    std::ostringstream os;
    const std::size_t kfc = std::min<std::size_t>(clip.keyframe_count, sim::kMaxKeyframesPerClip);
    os << "// Clip: " << label << "\n";
    os << "c.loop = " << (clip.loop != 0u ? 1 : 0) << ";\n";
    os << "c.keyframe_count = " << kfc << ";\n";
    for (std::size_t i = 0; i < kfc; ++i) {
        const sim::AnimKeyframe& kf = clip.keyframes[i];
        const std::size_t kc = std::min<std::size_t>(kf.key_count, sim::kMaxKeysPerKeyframe);
        os << "c.keyframes[" << i << "] = AnimKeyframe{" << kf.frame << ", {\n";
        for (std::size_t k = 0; k < kc; ++k) {
            const sim::BoneKey& b = kf.keys[k];
            const int ox_cm = static_cast<int>(std::llround((static_cast<double>(b.offset.x.raw) / 65536.0) * 100.0));
            const int oy_cm = static_cast<int>(std::llround((static_cast<double>(b.offset.y.raw) / 65536.0) * 100.0));
            const int oz_cm = static_cast<int>(std::llround((static_cast<double>(b.offset.z.raw) / 65536.0) * 100.0));
            auto signed_deg = [](sim::Angle16 a) -> int {
                const int16_t s = static_cast<int16_t>(a);
                return static_cast<int>(std::llround(static_cast<double>(s) * 360.0 / 65536.0));
            };
            os << "    bk(BoneId::" << bone_id_name(b.bone) << ", "
               << ox_cm << ", " << oy_cm << ", " << oz_cm << ", "
               << signed_deg(b.rx) << ", " << signed_deg(b.ry) << ", " << signed_deg(b.rz) << "),\n";
        }
        os << "}, " << kc << ", EaseCurve{"
           << kf.ease_out.p1x << ", " << kf.ease_out.p1y << ", "
           << kf.ease_out.p2x << ", " << kf.ease_out.p2y << "}};\n";
    }
    return os.str();
}

}  // namespace edgecase::app
