#include "app/input_driver.hpp"

#include <SDL3/SDL_keyboard.h>
#include <SDL3/SDL_scancode.h>
#include <SDL3/SDL_stdinc.h>

namespace edgecase::app {

namespace {

constexpr int16_t kTriggerPressThreshold = 8000;

}  // namespace

int GamepadSlotTable::add_device(uint32_t id, const std::string& name) {
    for (std::size_t i = 0; i < kMaxSlots; ++i) {
        if (entries_[i].connected && entries_[i].instance_id == id) {
            return static_cast<int>(i);
        }
    }
    for (std::size_t i = 0; i < kMaxSlots; ++i) {
        if (!entries_[i].connected) {
            entries_[i].connected = true;
            entries_[i].instance_id = id;
            entries_[i].name = name.empty() ? std::string("Gamepad") : name;
            return static_cast<int>(i);
        }
    }
    return -1;
}

int GamepadSlotTable::remove_device(uint32_t id) noexcept {
    for (std::size_t i = 0; i < kMaxSlots; ++i) {
        if (entries_[i].connected && entries_[i].instance_id == id) {
            entries_[i].connected = false;
            entries_[i].instance_id = 0u;
            entries_[i].name.clear();
            return static_cast<int>(i);
        }
    }
    return -1;
}

void GamepadSlotTable::clear() noexcept {
    for (auto& e : entries_) {
        e.connected = false;
        e.instance_id = 0u;
        e.name.clear();
    }
}

bool GamepadSlotTable::is_connected(std::size_t slot) const noexcept {
    return slot < kMaxSlots && entries_[slot].connected;
}

uint32_t GamepadSlotTable::instance_id(std::size_t slot) const noexcept {
    return (slot < kMaxSlots && entries_[slot].connected) ? entries_[slot].instance_id : 0u;
}

const char* GamepadSlotTable::name(std::size_t slot) const noexcept {
    if (slot < kMaxSlots && entries_[slot].connected) {
        return entries_[slot].name.c_str();
    }
    return "Disconnected";
}

std::size_t GamepadSlotTable::connected_count() const noexcept {
    std::size_t cnt = 0u;
    for (const auto& e : entries_) {
        if (e.connected) {
            ++cnt;
        }
    }
    return cnt;
}

int GamepadSlotTable::first_connected_slot() const noexcept {
    for (std::size_t i = 0; i < kMaxSlots; ++i) {
        if (entries_[i].connected) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

InputDriver::InputDriver() noexcept {
    configure_defaults_for_lab(false);
}

InputDriver::~InputDriver() {
    shutdown();
}

void InputDriver::init() {
    shutdown();
    int count = 0;
    SDL_JoystickID* ids = SDL_GetGamepads(&count);
    if (ids != nullptr) {
        for (int i = 0; i < count; ++i) {
            open_gamepad(ids[i]);
        }
        SDL_free(ids);
    }
    configure_defaults_for_lab(false);
}

void InputDriver::shutdown() {
    for (auto& h : handles_) {
        if (h != nullptr) {
            SDL_CloseGamepad(h);
            h = nullptr;
        }
    }
    slot_table_.clear();
}

void InputDriver::open_gamepad(SDL_JoystickID id) {
    SDL_Gamepad* handle = SDL_OpenGamepad(id);
    if (handle == nullptr) {
        return;
    }
    const char* raw_name = SDL_GetGamepadName(handle);
    const std::string name_str = (raw_name != nullptr && raw_name[0] != '\0') ? std::string(raw_name) : std::string("Gamepad");
    const int slot = slot_table_.add_device(static_cast<uint32_t>(id), name_str);
    if (slot < 0) {
        SDL_CloseGamepad(handle);
        return;
    }
    if (handles_[static_cast<std::size_t>(slot)] != nullptr &&
        handles_[static_cast<std::size_t>(slot)] != handle) {
        SDL_CloseGamepad(handle);
        return;
    }
    handles_[static_cast<std::size_t>(slot)] = handle;

    // Auto-assign newly plugged controller to P1 if user hasn't manually overridden P1.
    if (!slot_manual_[0] && slots_[0].kind == InputSourceKind::KeyboardP1) {
        slots_[0].kind = InputSourceKind::Gamepad;
        slots_[0].gamepad_slot = slot;
        slots_[0].tap_jump_enabled = true;
    }
}

void InputDriver::close_gamepad(SDL_JoystickID id) {
    const int removed = slot_table_.remove_device(static_cast<uint32_t>(id));
    if (removed >= 0 && static_cast<std::size_t>(removed) < handles_.size()) {
        if (handles_[static_cast<std::size_t>(removed)] != nullptr) {
            SDL_CloseGamepad(handles_[static_cast<std::size_t>(removed)]);
            handles_[static_cast<std::size_t>(removed)] = nullptr;
        }
    }

    // Only auto-fallback P1 to Keyboard P1 if P1 wasn't manually locked and its assigned pad left.
    if (!slot_manual_[0] &&
        slots_[0].kind == InputSourceKind::Gamepad &&
        !slot_table_.is_connected(static_cast<std::size_t>(slots_[0].gamepad_slot))) {
        const int next_gp = slot_table_.first_connected_slot();
        if (next_gp >= 0 && slots_[1].kind == InputSourceKind::Dummy) {
            slots_[0].gamepad_slot = next_gp;
        } else if (slot_table_.connected_count() == 0u) {
            slots_[0].kind = InputSourceKind::KeyboardP1;
            slots_[0].tap_jump_enabled = false;
        }
    }
}

void InputDriver::handle_event(const SDL_Event& ev) {
    if (ev.type == SDL_EVENT_GAMEPAD_ADDED) {
        open_gamepad(ev.gdevice.which);
    } else if (ev.type == SDL_EVENT_GAMEPAD_REMOVED) {
        close_gamepad(ev.gdevice.which);
    }
}

void InputDriver::configure_defaults_for_lab(bool preserve_manual) noexcept {
    if (!preserve_manual) {
        slot_manual_.fill(false);
    }
    if (!preserve_manual || !slot_manual_[0]) {
        const int gp0 = slot_table_.first_connected_slot();
        if (gp0 >= 0) {
            slots_[0] = PlayerInputSlot{InputSourceKind::Gamepad, gp0, true};
        } else {
            slots_[0] = PlayerInputSlot{InputSourceKind::KeyboardP1, 0, false};
        }
    }
    slots_[1] = PlayerInputSlot{InputSourceKind::Dummy, 0, false};
    for (std::size_t i = 2; i < sim::kMaxPlayers; ++i) {
        slots_[i] = PlayerInputSlot{InputSourceKind::None, 0, false};
    }
}

void InputDriver::configure_defaults_for_local(uint8_t player_count) noexcept {
    slot_manual_.fill(false);
    std::size_t next_gp_search = 0u;
    bool assigned_kb1 = false;
    bool assigned_kb2 = false;

    for (std::size_t i = 0; i < sim::kMaxPlayers; ++i) {
        if (i >= static_cast<std::size_t>(player_count)) {
            slots_[i] = PlayerInputSlot{InputSourceKind::None, 0, false};
            continue;
        }
        int found_gp = -1;
        while (next_gp_search < GamepadSlotTable::kMaxSlots) {
            if (slot_table_.is_connected(next_gp_search)) {
                found_gp = static_cast<int>(next_gp_search);
                ++next_gp_search;
                break;
            }
            ++next_gp_search;
        }
        if (found_gp >= 0) {
            slots_[i] = PlayerInputSlot{InputSourceKind::Gamepad, found_gp, true};
        } else if (!assigned_kb1) {
            slots_[i] = PlayerInputSlot{InputSourceKind::KeyboardP1, 0, false};
            assigned_kb1 = true;
        } else if (!assigned_kb2) {
            slots_[i] = PlayerInputSlot{InputSourceKind::KeyboardP2, 0, false};
            assigned_kb2 = true;
        } else {
            slots_[i] = PlayerInputSlot{InputSourceKind::None, 0, false};
        }
    }
}

sim::KeyboardState InputDriver::poll_keyboard_state() const noexcept {
    sim::KeyboardState kb{};
    int num_keys = 0;
    const bool* keys = SDL_GetKeyboardState(&num_keys);
    if (keys == nullptr || num_keys <= 0) {
        return kb;
    }

    auto set_if = [&](SDL_Scancode sc, sim::KeyCode kc) {
        const int idx = static_cast<int>(sc);
        if (idx >= 0 && idx < num_keys && keys[idx]) {
            kb.set(kc, true);
        }
    };

    set_if(SDL_SCANCODE_A, sim::KeyCode::A);
    set_if(SDL_SCANCODE_B, sim::KeyCode::B);
    set_if(SDL_SCANCODE_C, sim::KeyCode::C);
    set_if(SDL_SCANCODE_D, sim::KeyCode::D);
    set_if(SDL_SCANCODE_E, sim::KeyCode::E);
    set_if(SDL_SCANCODE_F, sim::KeyCode::F);
    set_if(SDL_SCANCODE_G, sim::KeyCode::G);
    set_if(SDL_SCANCODE_H, sim::KeyCode::H);
    set_if(SDL_SCANCODE_I, sim::KeyCode::I);
    set_if(SDL_SCANCODE_J, sim::KeyCode::J);
    set_if(SDL_SCANCODE_K, sim::KeyCode::K);
    set_if(SDL_SCANCODE_L, sim::KeyCode::L);
    set_if(SDL_SCANCODE_M, sim::KeyCode::M);
    set_if(SDL_SCANCODE_N, sim::KeyCode::N);
    set_if(SDL_SCANCODE_O, sim::KeyCode::O);
    set_if(SDL_SCANCODE_P, sim::KeyCode::P);
    set_if(SDL_SCANCODE_Q, sim::KeyCode::Q);
    set_if(SDL_SCANCODE_R, sim::KeyCode::R);
    set_if(SDL_SCANCODE_S, sim::KeyCode::S);
    set_if(SDL_SCANCODE_T, sim::KeyCode::T);
    set_if(SDL_SCANCODE_U, sim::KeyCode::U);
    set_if(SDL_SCANCODE_V, sim::KeyCode::V);
    set_if(SDL_SCANCODE_W, sim::KeyCode::W);
    set_if(SDL_SCANCODE_X, sim::KeyCode::X);
    set_if(SDL_SCANCODE_Y, sim::KeyCode::Y);
    set_if(SDL_SCANCODE_Z, sim::KeyCode::Z);

    set_if(SDL_SCANCODE_UP, sim::KeyCode::ArrowUp);
    set_if(SDL_SCANCODE_DOWN, sim::KeyCode::ArrowDown);
    set_if(SDL_SCANCODE_LEFT, sim::KeyCode::ArrowLeft);
    set_if(SDL_SCANCODE_RIGHT, sim::KeyCode::ArrowRight);

    set_if(SDL_SCANCODE_SPACE, sim::KeyCode::Space);
    set_if(SDL_SCANCODE_RETURN, sim::KeyCode::Enter);
    set_if(SDL_SCANCODE_LSHIFT, sim::KeyCode::LeftShift);
    set_if(SDL_SCANCODE_RSHIFT, sim::KeyCode::RightShift);
    set_if(SDL_SCANCODE_LCTRL, sim::KeyCode::LeftCtrl);
    set_if(SDL_SCANCODE_RCTRL, sim::KeyCode::RightCtrl);
    set_if(SDL_SCANCODE_TAB, sim::KeyCode::Tab);
    set_if(SDL_SCANCODE_COMMA, sim::KeyCode::Comma);
    set_if(SDL_SCANCODE_PERIOD, sim::KeyCode::Period);
    set_if(SDL_SCANCODE_SLASH, sim::KeyCode::Slash);
    set_if(SDL_SCANCODE_SEMICOLON, sim::KeyCode::Semicolon);
    set_if(SDL_SCANCODE_APOSTROPHE, sim::KeyCode::Quote);
    set_if(SDL_SCANCODE_LEFTBRACKET, sim::KeyCode::BracketLeft);
    set_if(SDL_SCANCODE_RIGHTBRACKET, sim::KeyCode::BracketRight);
    set_if(SDL_SCANCODE_ESCAPE, sim::KeyCode::Escape);

    return kb;
}

sim::GamepadState InputDriver::poll_gamepad_state(SDL_Gamepad* handle) const noexcept {
    sim::GamepadState gs{};
    if (handle == nullptr) {
        return gs;
    }

    gs.left_stick_x = SDL_GetGamepadAxis(handle, SDL_GAMEPAD_AXIS_LEFTX);
    const int32_t raw_y = static_cast<int32_t>(SDL_GetGamepadAxis(handle, SDL_GAMEPAD_AXIS_LEFTY));
    const int32_t inv_y = (raw_y <= -32768) ? 32767 : -raw_y;
    gs.left_stick_y = static_cast<int16_t>(inv_y);

    auto set_btn = [&](SDL_GamepadButton sdl_btn, sim::GamepadButton sim_btn) {
        if (SDL_GetGamepadButton(handle, sdl_btn)) {
            gs.buttons = static_cast<uint16_t>(gs.buttons | sim::gamepad_bit(sim_btn));
        }
    };

    set_btn(SDL_GAMEPAD_BUTTON_SOUTH, sim::GamepadButton::South);
    set_btn(SDL_GAMEPAD_BUTTON_EAST, sim::GamepadButton::East);
    set_btn(SDL_GAMEPAD_BUTTON_WEST, sim::GamepadButton::West);
    set_btn(SDL_GAMEPAD_BUTTON_NORTH, sim::GamepadButton::North);
    set_btn(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, sim::GamepadButton::LeftShoulder);
    set_btn(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, sim::GamepadButton::RightShoulder);
    set_btn(SDL_GAMEPAD_BUTTON_DPAD_UP, sim::GamepadButton::DPadUp);
    set_btn(SDL_GAMEPAD_BUTTON_DPAD_DOWN, sim::GamepadButton::DPadDown);
    set_btn(SDL_GAMEPAD_BUTTON_DPAD_LEFT, sim::GamepadButton::DPadLeft);
    set_btn(SDL_GAMEPAD_BUTTON_DPAD_RIGHT, sim::GamepadButton::DPadRight);
    set_btn(SDL_GAMEPAD_BUTTON_BACK, sim::GamepadButton::Select);
    set_btn(SDL_GAMEPAD_BUTTON_START, sim::GamepadButton::Start);

    if (SDL_GetGamepadAxis(handle, SDL_GAMEPAD_AXIS_LEFT_TRIGGER) > kTriggerPressThreshold) {
        gs.buttons = static_cast<uint16_t>(gs.buttons | sim::gamepad_bit(sim::GamepadButton::LeftTrigger));
    }
    if (SDL_GetGamepadAxis(handle, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) > kTriggerPressThreshold) {
        gs.buttons = static_cast<uint16_t>(gs.buttons | sim::gamepad_bit(sim::GamepadButton::RightTrigger));
    }
    return gs;
}

sim::FrameInputs InputDriver::poll_frame_inputs(bool suppress_keyboard) {
    const sim::KeyboardState kb = suppress_keyboard ? sim::KeyboardState{} : poll_keyboard_state();

    bool any_start = false;
    for (SDL_Gamepad* h : handles_) {
        if (h != nullptr && SDL_GetGamepadButton(h, SDL_GAMEPAD_BUTTON_START)) {
            any_start = true;
            break;
        }
    }
    if (any_start && !prev_any_start_) {
        pending_start_press_ = true;
    }
    prev_any_start_ = any_start;

    sim::FrameInputs out{};
    for (std::size_t i = 0; i < sim::kMaxPlayers; ++i) {
        const PlayerInputSlot& slot = slots_[i];
        switch (slot.kind) {
            case InputSourceKind::KeyboardP1: {
                sim::KeyboardBinding bind = sim::default_keyboard_p1_binding();
                bind.tap_jump = slot.tap_jump_enabled ? 1u : 0u;
                out.players[i] = sim::map_keyboard_to_input(kb, bind);
                break;
            }
            case InputSourceKind::KeyboardP2: {
                sim::KeyboardBinding bind = sim::default_keyboard_p2_binding();
                bind.tap_jump = slot.tap_jump_enabled ? 1u : 0u;
                out.players[i] = sim::map_keyboard_to_input(kb, bind);
                break;
            }
            case InputSourceKind::Gamepad: {
                if (slot.gamepad_slot >= 0 &&
                    static_cast<std::size_t>(slot.gamepad_slot) < GamepadSlotTable::kMaxSlots &&
                    slot_table_.is_connected(static_cast<std::size_t>(slot.gamepad_slot))) {
                    sim::GamepadBinding bind = sim::default_gamepad_binding();
                    bind.tap_jump = slot.tap_jump_enabled ? 1u : 0u;
                    const sim::GamepadState gs =
                        poll_gamepad_state(handles_[static_cast<std::size_t>(slot.gamepad_slot)]);
                    out.players[i] = sim::map_gamepad_to_input(gs, bind);
                }
                break;
            }
            case InputSourceKind::Dummy:
            case InputSourceKind::None:
            default:
                out.players[i] = sim::PlayerInput{};
                break;
        }
    }
    return out;
}

bool InputDriver::consume_start_pressed() noexcept {
    const bool hit = pending_start_press_;
    pending_start_press_ = false;
    return hit;
}

}  // namespace edgecase::app
