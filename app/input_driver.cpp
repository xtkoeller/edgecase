#include "app/input_driver.hpp"

#include <SDL3/SDL_keyboard.h>
#include <SDL3/SDL_scancode.h>
#include <SDL3/SDL_stdinc.h>

#include <algorithm>

namespace edgecase::app {

namespace {

constexpr int16_t kTriggerPressThreshold = 8000;

}  // namespace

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
    for (auto& gp : gamepads_) {
        if (gp.handle != nullptr) {
            SDL_CloseGamepad(gp.handle);
            gp.handle = nullptr;
        }
    }
    gamepads_.clear();
}

void InputDriver::open_gamepad(SDL_JoystickID id) {
    for (const auto& existing : gamepads_) {
        if (existing.instance_id == id) {
            return;
        }
    }
    SDL_Gamepad* handle = SDL_OpenGamepad(id);
    if (handle == nullptr) {
        return;
    }
    const char* raw_name = SDL_GetGamepadName(handle);
    GamepadEntry entry{};
    entry.instance_id = id;
    entry.handle = handle;
    entry.name = (raw_name != nullptr && raw_name[0] != '\0') ? std::string(raw_name) : std::string("Gamepad");
    gamepads_.push_back(std::move(entry));

    // Auto-assign first connected controller to P1 if user hasn't manually overridden P1.
    if (!slot_manual_[0] && slots_[0].kind == InputSourceKind::KeyboardP1 && !gamepads_.empty()) {
        slots_[0].kind = InputSourceKind::Gamepad;
        slots_[0].gamepad_slot = 0;
        slots_[0].tap_jump_enabled = true;
    }
}

void InputDriver::close_gamepad(SDL_JoystickID id) {
    auto it = std::find_if(gamepads_.begin(), gamepads_.end(), [id](const GamepadEntry& g) {
        return g.instance_id == id;
    });
    if (it != gamepads_.end()) {
        if (it->handle != nullptr) {
            SDL_CloseGamepad(it->handle);
        }
        gamepads_.erase(it);
    }

    // Fall back P1 cleanly to Keyboard P1 if no gamepads remain and slot wasn't forced.
    if (gamepads_.empty() && slots_[0].kind == InputSourceKind::Gamepad) {
        slots_[0].kind = InputSourceKind::KeyboardP1;
        slots_[0].tap_jump_enabled = false;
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
        if (!gamepads_.empty()) {
            slots_[0] = PlayerInputSlot{InputSourceKind::Gamepad, 0, true};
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
    std::size_t assigned_gamepads = 0u;
    bool assigned_kb1 = false;
    bool assigned_kb2 = false;

    for (std::size_t i = 0; i < sim::kMaxPlayers; ++i) {
        if (i >= static_cast<std::size_t>(player_count)) {
            slots_[i] = PlayerInputSlot{InputSourceKind::None, 0, false};
            continue;
        }
        if (assigned_gamepads < gamepads_.size()) {
            slots_[i] = PlayerInputSlot{InputSourceKind::Gamepad, static_cast<int>(assigned_gamepads), true};
            ++assigned_gamepads;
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

sim::GamepadState InputDriver::poll_gamepad_state(const GamepadEntry& entry) const noexcept {
    sim::GamepadState gs{};
    if (entry.handle == nullptr) {
        return gs;
    }

    gs.left_stick_x = SDL_GetGamepadAxis(entry.handle, SDL_GAMEPAD_AXIS_LEFTX);
    // SDL3 LEFTY is negative-up / positive-down; sim expects +32767 up / -32767 down.
    const int32_t raw_y = static_cast<int32_t>(SDL_GetGamepadAxis(entry.handle, SDL_GAMEPAD_AXIS_LEFTY));
    const int32_t inv_y = (raw_y <= -32768) ? 32767 : -raw_y;
    gs.left_stick_y = static_cast<int16_t>(inv_y);

    auto set_btn = [&](SDL_GamepadButton sdl_btn, sim::GamepadButton sim_btn) {
        if (SDL_GetGamepadButton(entry.handle, sdl_btn)) {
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

    if (SDL_GetGamepadAxis(entry.handle, SDL_GAMEPAD_AXIS_LEFT_TRIGGER) > kTriggerPressThreshold) {
        gs.buttons = static_cast<uint16_t>(gs.buttons | sim::gamepad_bit(sim::GamepadButton::LeftTrigger));
    }
    if (SDL_GetGamepadAxis(entry.handle, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) > kTriggerPressThreshold) {
        gs.buttons = static_cast<uint16_t>(gs.buttons | sim::gamepad_bit(sim::GamepadButton::RightTrigger));
    }
    return gs;
}

sim::FrameInputs InputDriver::poll_frame_inputs(bool suppress_keyboard) {
    const sim::KeyboardState kb = suppress_keyboard ? sim::KeyboardState{} : poll_keyboard_state();

    bool any_start = false;
    for (const auto& gp : gamepads_) {
        if (gp.handle != nullptr && SDL_GetGamepadButton(gp.handle, SDL_GAMEPAD_BUTTON_START)) {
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
                    static_cast<std::size_t>(slot.gamepad_slot) < gamepads_.size()) {
                    sim::GamepadBinding bind = sim::default_gamepad_binding();
                    bind.tap_jump = slot.tap_jump_enabled ? 1u : 0u;
                    const sim::GamepadState gs =
                        poll_gamepad_state(gamepads_[static_cast<std::size_t>(slot.gamepad_slot)]);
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

const char* InputDriver::gamepad_name(std::size_t idx) const noexcept {
    if (idx < gamepads_.size()) {
        return gamepads_[idx].name.c_str();
    }
    return "Disconnected";
}

}  // namespace edgecase::app
