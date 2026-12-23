#include "app/controls_config.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <optional>
#include <sstream>

namespace edgecase::app {

namespace {

constexpr int64_t kMinWalkStickMag = 10;
constexpr int64_t kMaxWalkStickMag = 127;
constexpr int64_t kMinDeadzone = 0;
constexpr int64_t kMaxDeadzone = 28000;

[[nodiscard]] std::optional<sim::KeyCode> parse_key_code(const std::string& name) noexcept {
    for (std::size_t i = 0; i < sim::kKeyCodeCount; ++i) {
        const auto kc = static_cast<sim::KeyCode>(i);
        if (name == key_code_name(kc)) {
            return kc;
        }
    }
    // Helpful aliases for hand-edited JSON files
    if (name == "Digit0") return sim::KeyCode::Digit0;
    if (name == "Digit1") return sim::KeyCode::Digit1;
    if (name == "Digit2") return sim::KeyCode::Digit2;
    if (name == "Digit3") return sim::KeyCode::Digit3;
    if (name == "Digit4") return sim::KeyCode::Digit4;
    if (name == "Digit5") return sim::KeyCode::Digit5;
    if (name == "Digit6") return sim::KeyCode::Digit6;
    if (name == "Digit7") return sim::KeyCode::Digit7;
    if (name == "Digit8") return sim::KeyCode::Digit8;
    if (name == "Digit9") return sim::KeyCode::Digit9;
    if (name == "Up") return sim::KeyCode::ArrowUp;
    if (name == "Down") return sim::KeyCode::ArrowDown;
    if (name == "Left") return sim::KeyCode::ArrowLeft;
    if (name == "Right") return sim::KeyCode::ArrowRight;
    return std::nullopt;
}

[[nodiscard]] std::optional<sim::GamepadButton> parse_gamepad_button(const std::string& name) noexcept {
    const uint8_t count = static_cast<uint8_t>(sim::GamepadButton::Count);
    for (uint8_t i = 0u; i < count; ++i) {
        const auto btn = static_cast<sim::GamepadButton>(i);
        if (name == gamepad_button_name(btn)) {
            return btn;
        }
    }
    return std::nullopt;
}

[[nodiscard]] nlohmann::json mask_to_json_array(uint16_t mask) {
    nlohmann::json arr = nlohmann::json::array();
    static constexpr std::array<sim::GamepadButton, 14> kOrder = {
        sim::GamepadButton::South,
        sim::GamepadButton::East,
        sim::GamepadButton::North,
        sim::GamepadButton::West,
        sim::GamepadButton::LeftShoulder,
        sim::GamepadButton::RightShoulder,
        sim::GamepadButton::LeftTrigger,
        sim::GamepadButton::RightTrigger,
        sim::GamepadButton::DPadUp,
        sim::GamepadButton::DPadDown,
        sim::GamepadButton::DPadLeft,
        sim::GamepadButton::DPadRight,
        sim::GamepadButton::Select,
        sim::GamepadButton::Start,
    };
    for (sim::GamepadButton btn : kOrder) {
        if ((mask & sim::gamepad_bit(btn)) != 0u) {
            arr.push_back(gamepad_button_name(btn));
        }
    }
    return arr;
}

void read_key_field(const nlohmann::json& obj, const char* field, sim::KeyCode& dst) noexcept {
    const auto it = obj.find(field);
    if (it == obj.end() || !it->is_string()) {
        return;
    }
    const auto parsed = parse_key_code(it->get<std::string>());
    if (parsed.has_value()) {
        dst = *parsed;
    }
}

void read_bool_u8_field(const nlohmann::json& obj, const char* field, uint8_t& dst) noexcept {
    const auto it = obj.find(field);
    if (it == obj.end()) {
        return;
    }
    if (it->is_boolean()) {
        dst = it->get<bool>() ? 1u : 0u;
    } else if (it->is_number_integer()) {
        dst = (it->get<int64_t>() != 0) ? 1u : 0u;
    }
}

void read_gamepad_mask_field(const nlohmann::json& obj, const char* field, uint16_t& dst) noexcept {
    const auto it = obj.find(field);
    if (it == obj.end()) {
        return;
    }
    if (it->is_string()) {
        const auto parsed = parse_gamepad_button(it->get<std::string>());
        if (parsed.has_value() && *parsed != sim::GamepadButton::Start) {
            dst = sim::gamepad_bit(*parsed);
        }
        return;
    }
    if (!it->is_array()) {
        return;
    }
    if (it->empty()) {
        dst = 0u;
        return;
    }
    uint16_t mask = 0u;
    bool saw_valid = false;
    for (const auto& elem : *it) {
        if (!elem.is_string()) {
            continue;
        }
        const auto parsed = parse_gamepad_button(elem.get<std::string>());
        if (parsed.has_value() && *parsed != sim::GamepadButton::Start) {
            mask = static_cast<uint16_t>(mask | sim::gamepad_bit(*parsed));
            saw_valid = true;
        }
    }
    if (saw_valid) {
        dst = mask;
    }
}

}  // namespace

ControlsConfig ControlsConfig::defaults() noexcept {
    ControlsConfig cfg{};
    for (std::size_t i = 0; i < sim::kMaxPlayers; ++i) {
        cfg.profiles[i].keyboard =
            ((i % 2u) == 1u) ? sim::default_keyboard_p2_binding() : sim::default_keyboard_p1_binding();
        cfg.profiles[i].gamepad = sim::default_gamepad_binding();
    }
    return cfg;
}

const char* control_action_name(ControlAction action) noexcept {
    switch (action) {
        case ControlAction::MoveLeft: return "Move Left";
        case ControlAction::MoveRight: return "Move Right";
        case ControlAction::MoveUp: return "Move Up";
        case ControlAction::MoveDown: return "Move Down";
        case ControlAction::WalkMod: return "Walk Mod";
        case ControlAction::Jump: return "Jump";
        case ControlAction::Attack: return "Attack";
        case ControlAction::Special: return "Special";
        case ControlAction::Shield: return "Shield";
        case ControlAction::Grab: return "Grab";
        case ControlAction::Taunt: return "Taunt";
    }
    return "Unknown";
}

const char* key_code_name(sim::KeyCode key) noexcept {
    switch (key) {
        case sim::KeyCode::None: return "None";
        case sim::KeyCode::A: return "A";
        case sim::KeyCode::B: return "B";
        case sim::KeyCode::C: return "C";
        case sim::KeyCode::D: return "D";
        case sim::KeyCode::E: return "E";
        case sim::KeyCode::F: return "F";
        case sim::KeyCode::G: return "G";
        case sim::KeyCode::H: return "H";
        case sim::KeyCode::I: return "I";
        case sim::KeyCode::J: return "J";
        case sim::KeyCode::K: return "K";
        case sim::KeyCode::L: return "L";
        case sim::KeyCode::M: return "M";
        case sim::KeyCode::N: return "N";
        case sim::KeyCode::O: return "O";
        case sim::KeyCode::P: return "P";
        case sim::KeyCode::Q: return "Q";
        case sim::KeyCode::R: return "R";
        case sim::KeyCode::S: return "S";
        case sim::KeyCode::T: return "T";
        case sim::KeyCode::U: return "U";
        case sim::KeyCode::V: return "V";
        case sim::KeyCode::W: return "W";
        case sim::KeyCode::X: return "X";
        case sim::KeyCode::Y: return "Y";
        case sim::KeyCode::Z: return "Z";
        case sim::KeyCode::Digit0: return "0";
        case sim::KeyCode::Digit1: return "1";
        case sim::KeyCode::Digit2: return "2";
        case sim::KeyCode::Digit3: return "3";
        case sim::KeyCode::Digit4: return "4";
        case sim::KeyCode::Digit5: return "5";
        case sim::KeyCode::Digit6: return "6";
        case sim::KeyCode::Digit7: return "7";
        case sim::KeyCode::Digit8: return "8";
        case sim::KeyCode::Digit9: return "9";
        case sim::KeyCode::ArrowUp: return "ArrowUp";
        case sim::KeyCode::ArrowDown: return "ArrowDown";
        case sim::KeyCode::ArrowLeft: return "ArrowLeft";
        case sim::KeyCode::ArrowRight: return "ArrowRight";
        case sim::KeyCode::Space: return "Space";
        case sim::KeyCode::Enter: return "Enter";
        case sim::KeyCode::LeftShift: return "LeftShift";
        case sim::KeyCode::RightShift: return "RightShift";
        case sim::KeyCode::LeftCtrl: return "LeftCtrl";
        case sim::KeyCode::RightCtrl: return "RightCtrl";
        case sim::KeyCode::Tab: return "Tab";
        case sim::KeyCode::Comma: return "Comma";
        case sim::KeyCode::Period: return "Period";
        case sim::KeyCode::Slash: return "Slash";
        case sim::KeyCode::Semicolon: return "Semicolon";
        case sim::KeyCode::Quote: return "Quote";
        case sim::KeyCode::BracketLeft: return "BracketLeft";
        case sim::KeyCode::BracketRight: return "BracketRight";
        case sim::KeyCode::Escape: return "Escape";
        case sim::KeyCode::Count: break;
    }
    return "None";
}

const char* gamepad_button_name(sim::GamepadButton btn) noexcept {
    switch (btn) {
        case sim::GamepadButton::South: return "South";
        case sim::GamepadButton::East: return "East";
        case sim::GamepadButton::West: return "West";
        case sim::GamepadButton::North: return "North";
        case sim::GamepadButton::LeftShoulder: return "LeftShoulder";
        case sim::GamepadButton::RightShoulder: return "RightShoulder";
        case sim::GamepadButton::LeftTrigger: return "LeftTrigger";
        case sim::GamepadButton::RightTrigger: return "RightTrigger";
        case sim::GamepadButton::DPadUp: return "DPadUp";
        case sim::GamepadButton::DPadDown: return "DPadDown";
        case sim::GamepadButton::DPadLeft: return "DPadLeft";
        case sim::GamepadButton::DPadRight: return "DPadRight";
        case sim::GamepadButton::Select: return "Select";
        case sim::GamepadButton::Start: return "Start";
        case sim::GamepadButton::Count: break;
    }
    return "Unknown";
}

std::string gamepad_mask_label(uint16_t mask) {
    if (mask == 0u) {
        return "Unbound";
    }
    static constexpr std::array<sim::GamepadButton, 14> kDisplayOrder = {
        sim::GamepadButton::South,
        sim::GamepadButton::East,
        sim::GamepadButton::North,
        sim::GamepadButton::West,
        sim::GamepadButton::LeftShoulder,
        sim::GamepadButton::RightShoulder,
        sim::GamepadButton::LeftTrigger,
        sim::GamepadButton::RightTrigger,
        sim::GamepadButton::DPadUp,
        sim::GamepadButton::DPadDown,
        sim::GamepadButton::DPadLeft,
        sim::GamepadButton::DPadRight,
        sim::GamepadButton::Select,
        sim::GamepadButton::Start,
    };
    std::string out;
    for (sim::GamepadButton btn : kDisplayOrder) {
        if ((mask & sim::gamepad_bit(btn)) != 0u) {
            if (!out.empty()) {
                out += " + ";
            }
            out += gamepad_button_name(btn);
        }
    }
    return out.empty() ? std::string("Unbound") : out;
}

std::string gamepad_mask_compact_label(uint16_t mask) {
    if (mask == 0u) {
        return "None";
    }
    auto short_name = [](sim::GamepadButton btn) noexcept -> const char* {
        switch (btn) {
            case sim::GamepadButton::South: return "A";
            case sim::GamepadButton::East: return "B";
            case sim::GamepadButton::West: return "X";
            case sim::GamepadButton::North: return "Y";
            case sim::GamepadButton::LeftShoulder: return "LB";
            case sim::GamepadButton::RightShoulder: return "RB";
            case sim::GamepadButton::LeftTrigger: return "LT";
            case sim::GamepadButton::RightTrigger: return "RT";
            case sim::GamepadButton::DPadUp: return "D-Up";
            case sim::GamepadButton::DPadDown: return "D-Dn";
            case sim::GamepadButton::DPadLeft: return "D-Lt";
            case sim::GamepadButton::DPadRight: return "D-Rt";
            case sim::GamepadButton::Select: return "Back";
            case sim::GamepadButton::Start: return "Start";
            case sim::GamepadButton::Count: break;
        }
        return "?";
    };
    static constexpr std::array<sim::GamepadButton, 14> kOrder = {
        sim::GamepadButton::South,
        sim::GamepadButton::East,
        sim::GamepadButton::West,
        sim::GamepadButton::North,
        sim::GamepadButton::LeftShoulder,
        sim::GamepadButton::RightShoulder,
        sim::GamepadButton::LeftTrigger,
        sim::GamepadButton::RightTrigger,
        sim::GamepadButton::DPadUp,
        sim::GamepadButton::DPadDown,
        sim::GamepadButton::DPadLeft,
        sim::GamepadButton::DPadRight,
        sim::GamepadButton::Select,
        sim::GamepadButton::Start,
    };
    std::string out;
    for (sim::GamepadButton btn : kOrder) {
        if ((mask & sim::gamepad_bit(btn)) != 0u) {
            if (!out.empty()) {
                out += " / ";
            }
            out += short_name(btn);
        }
    }
    return out.empty() ? std::string("None") : out;
}

sim::KeyCode* keyboard_action_slot(sim::KeyboardBinding& kb, ControlAction action) noexcept {
    switch (action) {
        case ControlAction::MoveLeft: return &kb.move_left;
        case ControlAction::MoveRight: return &kb.move_right;
        case ControlAction::MoveUp: return &kb.move_up;
        case ControlAction::MoveDown: return &kb.move_down;
        case ControlAction::WalkMod: return &kb.walk_modifier;
        case ControlAction::Jump: return &kb.jump;
        case ControlAction::Attack: return &kb.attack;
        case ControlAction::Special: return &kb.special;
        case ControlAction::Shield: return &kb.shield;
        case ControlAction::Grab: return &kb.grab;
        case ControlAction::Taunt: return &kb.taunt;
    }
    return nullptr;
}

const sim::KeyCode* keyboard_action_slot(const sim::KeyboardBinding& kb, ControlAction action) noexcept {
    switch (action) {
        case ControlAction::MoveLeft: return &kb.move_left;
        case ControlAction::MoveRight: return &kb.move_right;
        case ControlAction::MoveUp: return &kb.move_up;
        case ControlAction::MoveDown: return &kb.move_down;
        case ControlAction::WalkMod: return &kb.walk_modifier;
        case ControlAction::Jump: return &kb.jump;
        case ControlAction::Attack: return &kb.attack;
        case ControlAction::Special: return &kb.special;
        case ControlAction::Shield: return &kb.shield;
        case ControlAction::Grab: return &kb.grab;
        case ControlAction::Taunt: return &kb.taunt;
    }
    return nullptr;
}

uint16_t* gamepad_action_mask(sim::GamepadBinding& gp, ControlAction action) noexcept {
    switch (action) {
        case ControlAction::Jump: return &gp.jump_mask;
        case ControlAction::Attack: return &gp.attack_mask;
        case ControlAction::Special: return &gp.special_mask;
        case ControlAction::Shield: return &gp.shield_mask;
        case ControlAction::Grab: return &gp.grab_mask;
        case ControlAction::Taunt: return &gp.taunt_mask;
        case ControlAction::MoveLeft:
        case ControlAction::MoveRight:
        case ControlAction::MoveUp:
        case ControlAction::MoveDown:
        case ControlAction::WalkMod:
            return nullptr;
    }
    return nullptr;
}

const uint16_t* gamepad_action_mask(const sim::GamepadBinding& gp, ControlAction action) noexcept {
    switch (action) {
        case ControlAction::Jump: return &gp.jump_mask;
        case ControlAction::Attack: return &gp.attack_mask;
        case ControlAction::Special: return &gp.special_mask;
        case ControlAction::Shield: return &gp.shield_mask;
        case ControlAction::Grab: return &gp.grab_mask;
        case ControlAction::Taunt: return &gp.taunt_mask;
        case ControlAction::MoveLeft:
        case ControlAction::MoveRight:
        case ControlAction::MoveUp:
        case ControlAction::MoveDown:
        case ControlAction::WalkMod:
            return nullptr;
    }
    return nullptr;
}

uint16_t find_fresh_bindable_gamepad_button(uint16_t prev_mask, uint16_t curr_mask) noexcept {
    const uint16_t valid_bits =
        static_cast<uint16_t>((1u << static_cast<uint8_t>(sim::GamepadButton::Count)) - 1u);
    const uint16_t bindable =
        static_cast<uint16_t>(valid_bits & static_cast<uint16_t>(~sim::gamepad_bit(sim::GamepadButton::Start)));
    const uint16_t fresh = static_cast<uint16_t>(curr_mask & static_cast<uint16_t>(~prev_mask) & bindable);
    if (fresh == 0u) {
        return 0u;
    }
    const uint8_t count = static_cast<uint8_t>(sim::GamepadButton::Count);
    for (uint8_t b = 0u; b < count; ++b) {
        const uint16_t bit = static_cast<uint16_t>(1u << b);
        if ((fresh & bit) != 0u) {
            return bit;
        }
    }
    return 0u;
}

std::string serialize_controls_json(const ControlsConfig& cfg) {
    nlohmann::json root;
    root["version"] = 1;
    root["rumble_enabled"] = cfg.rumble_enabled;
    nlohmann::json players = nlohmann::json::array();

    for (std::size_t i = 0; i < sim::kMaxPlayers; ++i) {
        const auto& kb = cfg.profiles[i].keyboard;
        const auto& gp = cfg.profiles[i].gamepad;

        nlohmann::json kb_obj = {
            {"move_left", key_code_name(kb.move_left)},
            {"move_right", key_code_name(kb.move_right)},
            {"move_up", key_code_name(kb.move_up)},
            {"move_down", key_code_name(kb.move_down)},
            {"walk_modifier", key_code_name(kb.walk_modifier)},
            {"jump", key_code_name(kb.jump)},
            {"attack", key_code_name(kb.attack)},
            {"special", key_code_name(kb.special)},
            {"shield", key_code_name(kb.shield)},
            {"grab", key_code_name(kb.grab)},
            {"taunt", key_code_name(kb.taunt)},
            {"walk_stick_mag", static_cast<int>(kb.walk_stick_mag)},
            {"tap_jump", kb.tap_jump != 0u},
        };

        nlohmann::json gp_obj = {
            {"jump", mask_to_json_array(gp.jump_mask)},
            {"attack", mask_to_json_array(gp.attack_mask)},
            {"special", mask_to_json_array(gp.special_mask)},
            {"shield", mask_to_json_array(gp.shield_mask)},
            {"grab", mask_to_json_array(gp.grab_mask)},
            {"taunt", mask_to_json_array(gp.taunt_mask)},
            {"deadzone", static_cast<int>(gp.deadzone)},
            {"invert_y", gp.invert_y != 0u},
            {"dpad_as_stick", gp.dpad_as_stick != 0u},
            {"tap_jump", gp.tap_jump != 0u},
        };

        players.push_back(nlohmann::json{
            {"keyboard", std::move(kb_obj)},
            {"gamepad", std::move(gp_obj)},
        });
    }

    root["players"] = std::move(players);
    return root.dump(2);
}

bool deserialize_controls_json(const std::string& json_text, ControlsConfig& out_cfg) {
    out_cfg = ControlsConfig::defaults();
    try {
        const nlohmann::json root = nlohmann::json::parse(json_text, nullptr, false);
        if (root.is_discarded() || !root.is_object()) {
            return false;
        }

        ControlsConfig result = ControlsConfig::defaults();
        const auto rit = root.find("rumble_enabled");
        if (rit != root.end() && rit->is_boolean()) {
            result.rumble_enabled = rit->get<bool>();
        }
        const auto pit = root.find("players");
        if (pit != root.end() && pit->is_array()) {
            const std::size_t n = std::min<std::size_t>(pit->size(), sim::kMaxPlayers);
            for (std::size_t i = 0; i < n; ++i) {
                const auto& p = (*pit)[i];
                if (!p.is_object()) {
                    continue;
                }

                const auto kbit = p.find("keyboard");
                if (kbit != p.end() && kbit->is_object()) {
                    auto& kb = result.profiles[i].keyboard;
                    read_key_field(*kbit, "move_left", kb.move_left);
                    read_key_field(*kbit, "move_right", kb.move_right);
                    read_key_field(*kbit, "move_up", kb.move_up);
                    read_key_field(*kbit, "move_down", kb.move_down);
                    read_key_field(*kbit, "walk_modifier", kb.walk_modifier);
                    read_key_field(*kbit, "jump", kb.jump);
                    read_key_field(*kbit, "attack", kb.attack);
                    read_key_field(*kbit, "special", kb.special);
                    read_key_field(*kbit, "shield", kb.shield);
                    read_key_field(*kbit, "grab", kb.grab);
                    read_key_field(*kbit, "taunt", kb.taunt);

                    const auto wmit = kbit->find("walk_stick_mag");
                    if (wmit != kbit->end() && wmit->is_number_integer()) {
                        const int64_t clamped = std::clamp(wmit->get<int64_t>(), kMinWalkStickMag, kMaxWalkStickMag);
                        kb.walk_stick_mag = static_cast<int8_t>(clamped);
                    }
                    read_bool_u8_field(*kbit, "tap_jump", kb.tap_jump);
                }

                const auto gpit = p.find("gamepad");
                if (gpit != p.end() && gpit->is_object()) {
                    auto& gp = result.profiles[i].gamepad;
                    read_gamepad_mask_field(*gpit, "jump", gp.jump_mask);
                    read_gamepad_mask_field(*gpit, "attack", gp.attack_mask);
                    read_gamepad_mask_field(*gpit, "special", gp.special_mask);
                    read_gamepad_mask_field(*gpit, "shield", gp.shield_mask);
                    read_gamepad_mask_field(*gpit, "grab", gp.grab_mask);
                    read_gamepad_mask_field(*gpit, "taunt", gp.taunt_mask);

                    const auto dzit = gpit->find("deadzone");
                    if (dzit != gpit->end() && dzit->is_number_integer()) {
                        const int64_t clamped = std::clamp(dzit->get<int64_t>(), kMinDeadzone, kMaxDeadzone);
                        gp.deadzone = static_cast<int16_t>(clamped);
                    }
                    read_bool_u8_field(*gpit, "invert_y", gp.invert_y);
                    read_bool_u8_field(*gpit, "dpad_as_stick", gp.dpad_as_stick);
                    read_bool_u8_field(*gpit, "tap_jump", gp.tap_jump);
                }
            }
        }

        out_cfg = result;
        return true;
    } catch (...) {
        out_cfg = ControlsConfig::defaults();
        return false;
    }
}

bool save_controls_file(const std::string& path, const ControlsConfig& cfg) {
    const std::string tmp_path = path + ".tmp";
    {
        std::ofstream ofs(tmp_path, std::ios::binary | std::ios::trunc);
        if (!ofs.is_open()) {
            return false;
        }
        const std::string text = serialize_controls_json(cfg);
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

bool load_controls_file(const std::string& path, ControlsConfig& out_cfg) {
    out_cfg = ControlsConfig::defaults();
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs.is_open()) {
        return false;
    }
    std::ostringstream ss;
    ss << ifs.rdbuf();
    return deserialize_controls_json(ss.str(), out_cfg);
}

}  // namespace edgecase::app
