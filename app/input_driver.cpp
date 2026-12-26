#include "app/input_driver.hpp"

#include "sim/character.hpp"

#include <SDL3/SDL_keyboard.h>
#include <SDL3/SDL_scancode.h>
#include <SDL3/SDL_stdinc.h>

#include <algorithm>
#include <cmath>

namespace edgecase::app {

namespace {

constexpr int16_t kTriggerPressThreshold = 8000;
constexpr float kCouchStickEnterThreshold = 0.55f;
constexpr float kCouchStickExitThreshold = 0.20f;
constexpr int kBuiltInFighterCount = static_cast<int>(sim::kBuiltInCharacterCount);
constexpr uint16_t kPotgSkipButtonMask = kCouchBtnSouth | kCouchBtnEast | kCouchBtnStart;

[[nodiscard]] uint16_t read_sdl_couch_buttons(SDL_Gamepad* handle) noexcept {
    if (handle == nullptr) {
        return 0u;
    }
    uint16_t mask = 0u;
    if (SDL_GetGamepadButton(handle, SDL_GAMEPAD_BUTTON_SOUTH)) {
        mask = static_cast<uint16_t>(mask | kCouchBtnSouth);
    }
    if (SDL_GetGamepadButton(handle, SDL_GAMEPAD_BUTTON_EAST)) {
        mask = static_cast<uint16_t>(mask | kCouchBtnEast);
    }
    if (SDL_GetGamepadButton(handle, SDL_GAMEPAD_BUTTON_WEST)) {
        mask = static_cast<uint16_t>(mask | kCouchBtnWest);
    }
    if (SDL_GetGamepadButton(handle, SDL_GAMEPAD_BUTTON_NORTH)) {
        mask = static_cast<uint16_t>(mask | kCouchBtnNorth);
    }
    if (SDL_GetGamepadButton(handle, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER)) {
        mask = static_cast<uint16_t>(mask | kCouchBtnLB);
    }
    if (SDL_GetGamepadButton(handle, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER)) {
        mask = static_cast<uint16_t>(mask | kCouchBtnRB);
    }
    if (SDL_GetGamepadButton(handle, SDL_GAMEPAD_BUTTON_START)) {
        mask = static_cast<uint16_t>(mask | kCouchBtnStart);
    }
    if (SDL_GetGamepadButton(handle, SDL_GAMEPAD_BUTTON_DPAD_LEFT)) {
        mask = static_cast<uint16_t>(mask | kCouchBtnDLeft);
    }
    if (SDL_GetGamepadButton(handle, SDL_GAMEPAD_BUTTON_DPAD_RIGHT)) {
        mask = static_cast<uint16_t>(mask | kCouchBtnDRight);
    }
    return mask;
}

[[nodiscard]] sim::CharacterId cycle_builtin_fighter(sim::CharacterId cid, int delta) noexcept {
    const int cur = (static_cast<int>(cid) >= 0 && static_cast<int>(cid) < kBuiltInFighterCount)
                        ? static_cast<int>(cid)
                        : 0;
    const int next = ((cur + delta) % kBuiltInFighterCount + kBuiltInFighterCount) % kBuiltInFighterCount;
    return static_cast<sim::CharacterId>(next);
}

[[nodiscard]] sim::KeyCode sdl_scancode_to_keycode(SDL_Scancode sc) noexcept {
    switch (sc) {
        case SDL_SCANCODE_A: return sim::KeyCode::A;
        case SDL_SCANCODE_B: return sim::KeyCode::B;
        case SDL_SCANCODE_C: return sim::KeyCode::C;
        case SDL_SCANCODE_D: return sim::KeyCode::D;
        case SDL_SCANCODE_E: return sim::KeyCode::E;
        case SDL_SCANCODE_F: return sim::KeyCode::F;
        case SDL_SCANCODE_G: return sim::KeyCode::G;
        case SDL_SCANCODE_H: return sim::KeyCode::H;
        case SDL_SCANCODE_I: return sim::KeyCode::I;
        case SDL_SCANCODE_J: return sim::KeyCode::J;
        case SDL_SCANCODE_K: return sim::KeyCode::K;
        case SDL_SCANCODE_L: return sim::KeyCode::L;
        case SDL_SCANCODE_M: return sim::KeyCode::M;
        case SDL_SCANCODE_N: return sim::KeyCode::N;
        case SDL_SCANCODE_O: return sim::KeyCode::O;
        case SDL_SCANCODE_P: return sim::KeyCode::P;
        case SDL_SCANCODE_Q: return sim::KeyCode::Q;
        case SDL_SCANCODE_R: return sim::KeyCode::R;
        case SDL_SCANCODE_S: return sim::KeyCode::S;
        case SDL_SCANCODE_T: return sim::KeyCode::T;
        case SDL_SCANCODE_U: return sim::KeyCode::U;
        case SDL_SCANCODE_V: return sim::KeyCode::V;
        case SDL_SCANCODE_W: return sim::KeyCode::W;
        case SDL_SCANCODE_X: return sim::KeyCode::X;
        case SDL_SCANCODE_Y: return sim::KeyCode::Y;
        case SDL_SCANCODE_Z: return sim::KeyCode::Z;
        case SDL_SCANCODE_0: return sim::KeyCode::Digit0;
        case SDL_SCANCODE_1: return sim::KeyCode::Digit1;
        case SDL_SCANCODE_2: return sim::KeyCode::Digit2;
        case SDL_SCANCODE_3: return sim::KeyCode::Digit3;
        case SDL_SCANCODE_4: return sim::KeyCode::Digit4;
        case SDL_SCANCODE_5: return sim::KeyCode::Digit5;
        case SDL_SCANCODE_6: return sim::KeyCode::Digit6;
        case SDL_SCANCODE_7: return sim::KeyCode::Digit7;
        case SDL_SCANCODE_8: return sim::KeyCode::Digit8;
        case SDL_SCANCODE_9: return sim::KeyCode::Digit9;
        case SDL_SCANCODE_UP: return sim::KeyCode::ArrowUp;
        case SDL_SCANCODE_DOWN: return sim::KeyCode::ArrowDown;
        case SDL_SCANCODE_LEFT: return sim::KeyCode::ArrowLeft;
        case SDL_SCANCODE_RIGHT: return sim::KeyCode::ArrowRight;
        case SDL_SCANCODE_SPACE: return sim::KeyCode::Space;
        case SDL_SCANCODE_RETURN: return sim::KeyCode::Enter;
        case SDL_SCANCODE_LSHIFT: return sim::KeyCode::LeftShift;
        case SDL_SCANCODE_RSHIFT: return sim::KeyCode::RightShift;
        case SDL_SCANCODE_LCTRL: return sim::KeyCode::LeftCtrl;
        case SDL_SCANCODE_RCTRL: return sim::KeyCode::RightCtrl;
        case SDL_SCANCODE_TAB: return sim::KeyCode::Tab;
        case SDL_SCANCODE_COMMA: return sim::KeyCode::Comma;
        case SDL_SCANCODE_PERIOD: return sim::KeyCode::Period;
        case SDL_SCANCODE_SLASH: return sim::KeyCode::Slash;
        case SDL_SCANCODE_SEMICOLON: return sim::KeyCode::Semicolon;
        case SDL_SCANCODE_APOSTROPHE: return sim::KeyCode::Quote;
        case SDL_SCANCODE_LEFTBRACKET: return sim::KeyCode::BracketLeft;
        case SDL_SCANCODE_RIGHTBRACKET: return sim::KeyCode::BracketRight;
        default: return sim::KeyCode::None;
    }
}

[[nodiscard]] uint16_t sdl_gamepad_button_to_sim_bit(uint8_t button) noexcept {
    switch (static_cast<SDL_GamepadButton>(button)) {
        case SDL_GAMEPAD_BUTTON_SOUTH: return sim::gamepad_bit(sim::GamepadButton::South);
        case SDL_GAMEPAD_BUTTON_EAST: return sim::gamepad_bit(sim::GamepadButton::East);
        case SDL_GAMEPAD_BUTTON_WEST: return sim::gamepad_bit(sim::GamepadButton::West);
        case SDL_GAMEPAD_BUTTON_NORTH: return sim::gamepad_bit(sim::GamepadButton::North);
        case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER: return sim::gamepad_bit(sim::GamepadButton::LeftShoulder);
        case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER: return sim::gamepad_bit(sim::GamepadButton::RightShoulder);
        case SDL_GAMEPAD_BUTTON_DPAD_UP: return sim::gamepad_bit(sim::GamepadButton::DPadUp);
        case SDL_GAMEPAD_BUTTON_DPAD_DOWN: return sim::gamepad_bit(sim::GamepadButton::DPadDown);
        case SDL_GAMEPAD_BUTTON_DPAD_LEFT: return sim::gamepad_bit(sim::GamepadButton::DPadLeft);
        case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: return sim::gamepad_bit(sim::GamepadButton::DPadRight);
        case SDL_GAMEPAD_BUTTON_BACK: return sim::gamepad_bit(sim::GamepadButton::Select);
        case SDL_GAMEPAD_BUTTON_START: return sim::gamepad_bit(sim::GamepadButton::Start);
        default: return 0u;
    }
}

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
    stop_all_rumble();
    for (std::size_t g = 0u; g < handles_.size(); ++g) {
        if (handles_[g] != nullptr && !virtual_pad_[g]) {
            SDL_CloseGamepad(handles_[g]);
        }
        handles_[g] = nullptr;
        virtual_pad_[g] = false;
    }
    slot_table_.clear();
    cancel_rebind();
    cancel_claim_controller();
    swallow_key_ = sim::KeyCode::None;
    swallow_gamepad_slot_ = -1;
    swallow_gamepad_bit_ = 0u;
    menu_swallow_masks_.fill(0u);
    prev_gp_start_.fill(false);
    pending_start_press_ = false;
    pending_start_gp_slot_ = -1;
    prev_gp_cancel_.fill(false);
    pending_cancel_press_ = false;
    pending_cancel_gp_slot_ = -1;
    prev_couch_buttons_.fill(0u);
    prev_potg_skip_buttons_.fill(0u);
    couch_stick_dir_latched_.fill(0);
    virtual_couch_active_.fill(false);
    virtual_couch_buttons_.fill(0u);
    virtual_couch_stick_x_.fill(0);
    newly_connected_gp_mask_ = 0u;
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
    newly_connected_gp_mask_ = static_cast<uint8_t>(
        newly_connected_gp_mask_ | static_cast<uint8_t>(1u << static_cast<unsigned>(slot)));

    // Auto-assign newly plugged controller to P1 if user hasn't manually overridden P1.
    if (!slot_manual_[0] &&
        (slots_[0].kind == InputSourceKind::KeyboardP1 || slots_[0].kind == InputSourceKind::KeyboardP2)) {
        slots_[0].kind = InputSourceKind::Gamepad;
        slots_[0].gamepad_slot = slot;
        sync_slot_tap_jump(0u);
    }
}

void InputDriver::close_gamepad(SDL_JoystickID id) {
    const int removed = slot_table_.remove_device(static_cast<uint32_t>(id));
    if (removed >= 0 && static_cast<std::size_t>(removed) < handles_.size()) {
        const std::size_t ridx = static_cast<std::size_t>(removed);
        if (handles_[ridx] != nullptr && !virtual_pad_[ridx]) {
            SDL_CloseGamepad(handles_[ridx]);
        }
        handles_[ridx] = nullptr;
        virtual_pad_[ridx] = false;
    }

    if (rebind_.active && rebind_.is_gamepad && rebind_.gamepad_slot == removed) {
        cancel_rebind();
    }
    if (removed >= 0 && removed == swallow_gamepad_slot_) {
        swallow_gamepad_slot_ = -1;
        swallow_gamepad_bit_ = 0u;
    }
    if (removed >= 0 && static_cast<std::size_t>(removed) < GamepadSlotTable::kMaxSlots) {
        const std::size_t ridx = static_cast<std::size_t>(removed);
        prev_gp_start_[ridx] = false;
        prev_gp_cancel_[ridx] = false;
        claim_baseline_masks_[ridx] = 0u;
        menu_swallow_masks_[ridx] = 0u;
        prev_couch_buttons_[ridx] = 0u;
        prev_potg_skip_buttons_[ridx] = 0u;
        couch_stick_dir_latched_[ridx] = 0;
        virtual_couch_active_[ridx] = false;
        virtual_couch_buttons_[ridx] = 0u;
        virtual_couch_stick_x_[ridx] = 0;
        newly_connected_gp_mask_ = static_cast<uint8_t>(
            newly_connected_gp_mask_ & static_cast<uint8_t>(~(1u << static_cast<unsigned>(removed))));
        if (pending_start_gp_slot_ == removed) {
            pending_start_press_ = false;
            pending_start_gp_slot_ = -1;
        }
        if (pending_cancel_gp_slot_ == removed) {
            pending_cancel_press_ = false;
            pending_cancel_gp_slot_ = -1;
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
            sync_slot_tap_jump(0u);
        }
    }
}

void InputDriver::handle_event(const SDL_Event& ev) {
    if (ev.type == SDL_EVENT_GAMEPAD_ADDED) {
        open_gamepad(ev.gdevice.which);
    } else if (ev.type == SDL_EVENT_GAMEPAD_REMOVED) {
        close_gamepad(ev.gdevice.which);
    } else if (ev.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && claim_active_) {
        const int gp_slot = find_gamepad_slot_by_instance_id(static_cast<uint32_t>(ev.gbutton.which));
        if (gp_slot >= 0) {
            const std::size_t gidx = static_cast<std::size_t>(gp_slot);
            uint16_t mask = sdl_gamepad_button_to_sim_bit(ev.gbutton.button);
            if (handles_[gidx] != nullptr && !virtual_pad_[gidx]) {
                mask = static_cast<uint16_t>(mask | poll_gamepad_state(handles_[gidx]).buttons);
            }
            complete_claim_with_gamepad(gp_slot, mask);
        }
    } else if (ev.type == SDL_EVENT_KEY_DOWN && !ev.key.repeat && claim_active_) {
        if (ev.key.scancode == SDL_SCANCODE_ESCAPE) {
            cancel_claim_controller();
            return;
        }
    } else if (ev.type == SDL_EVENT_KEY_DOWN && !ev.key.repeat && rebind_.active) {
        if (ev.key.scancode == SDL_SCANCODE_ESCAPE) {
            cancel_rebind();
            return;
        }
        if (!rebind_.is_gamepad && rebind_.player_slot < sim::kMaxPlayers) {
            const sim::KeyCode kc = sdl_scancode_to_keycode(ev.key.scancode);
            if (kc != sim::KeyCode::None) {
                sim::KeyCode* dst = keyboard_action_slot(
                    controls_.profiles[rebind_.player_slot].keyboard, rebind_.action);
                if (dst != nullptr) {
                    *dst = kc;
                    controls_dirty_ = true;
                    swallow_key_ = kc;
                }
                cancel_rebind();
            }
        }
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
    sync_all_slot_tap_jumps();
}

void InputDriver::configure_defaults_for_local(uint8_t player_count, bool preserve_manual) noexcept {
    if (!preserve_manual) {
        slot_manual_.fill(false);
    }

    std::array<bool, GamepadSlotTable::kMaxSlots> used_gp{};
    bool assigned_kb1 = false;
    bool assigned_any_human = false;

    if (preserve_manual) {
        for (std::size_t i = 0; i < sim::kMaxPlayers; ++i) {
            if (i >= static_cast<std::size_t>(player_count) || !slot_manual_[i]) {
                continue;
            }
            if (slots_[i].kind == InputSourceKind::Gamepad &&
                slots_[i].gamepad_slot >= 0 &&
                static_cast<std::size_t>(slots_[i].gamepad_slot) < GamepadSlotTable::kMaxSlots) {
                used_gp[static_cast<std::size_t>(slots_[i].gamepad_slot)] = true;
                assigned_any_human = true;
            } else if (slots_[i].kind == InputSourceKind::KeyboardP1) {
                assigned_kb1 = true;
                assigned_any_human = true;
            } else if (slots_[i].kind == InputSourceKind::KeyboardP2) {
                assigned_any_human = true;
            }
        }
    }

    std::size_t next_gp_search = 0u;
    for (std::size_t i = 0; i < sim::kMaxPlayers; ++i) {
        if (i >= static_cast<std::size_t>(player_count)) {
            slots_[i] = PlayerInputSlot{InputSourceKind::None, 0, false, sim::kDefaultCpuLevel};
            slot_manual_[i] = false;
            continue;
        }
        if (preserve_manual && slot_manual_[i]) {
            continue;
        }
        int found_gp = -1;
        while (next_gp_search < GamepadSlotTable::kMaxSlots) {
            const std::size_t cand = next_gp_search++;
            if (slot_table_.is_connected(cand) && !used_gp[cand]) {
                used_gp[cand] = true;
                found_gp = static_cast<int>(cand);
                break;
            }
        }
        if (found_gp >= 0) {
            slots_[i] = PlayerInputSlot{InputSourceKind::Gamepad, found_gp, true, sim::kDefaultCpuLevel};
            assigned_any_human = true;
        } else if (!assigned_any_human && !assigned_kb1) {
            slots_[i] = PlayerInputSlot{InputSourceKind::KeyboardP1, 0, false, sim::kDefaultCpuLevel};
            assigned_kb1 = true;
            assigned_any_human = true;
        } else {
            slots_[i] = PlayerInputSlot{InputSourceKind::Cpu, 0, false, sim::kDefaultCpuLevel};
        }
    }
    sync_all_slot_tap_jumps();
}

void sync_input_slots_to_session_cpu(
    const std::array<PlayerInputSlot, sim::kMaxPlayers>& slots,
    SessionController& session) noexcept {
    for (std::size_t i = 0u; i < sim::kMaxPlayers; ++i) {
        if (slots[i].kind == InputSourceKind::Cpu) {
            const uint8_t lv = static_cast<uint8_t>(std::clamp<int>(
                static_cast<int>(slots[i].cpu_level),
                static_cast<int>(sim::kMinCpuLevel),
                static_cast<int>(sim::kMaxCpuLevel)));
            session.set_cpu_level(i, lv);
        } else {
            session.set_cpu_level(i, 0u);
        }
    }
}

void InputDriver::set_controls(const ControlsConfig& cfg) noexcept {
    controls_ = cfg;
    cancel_rebind();
    sync_all_slot_tap_jumps();
}

void InputDriver::sync_slot_tap_jump(std::size_t slot) noexcept {
    if (slot >= sim::kMaxPlayers) {
        return;
    }
    if (slots_[slot].kind == InputSourceKind::Gamepad) {
        slots_[slot].tap_jump_enabled = (controls_.profiles[slot].gamepad.tap_jump != 0u);
    } else if (slots_[slot].kind == InputSourceKind::KeyboardP1 ||
               slots_[slot].kind == InputSourceKind::KeyboardP2) {
        slots_[slot].tap_jump_enabled = (controls_.profiles[slot].keyboard.tap_jump != 0u);
    } else {
        slots_[slot].tap_jump_enabled = false;
    }
}

void InputDriver::sync_all_slot_tap_jumps() noexcept {
    for (std::size_t i = 0; i < sim::kMaxPlayers; ++i) {
        sync_slot_tap_jump(i);
    }
}

void InputDriver::begin_rebind_keyboard(std::size_t slot, ControlAction action) noexcept {
    if (slot >= sim::kMaxPlayers ||
        keyboard_action_slot(controls_.profiles[slot].keyboard, action) == nullptr) {
        return;
    }
    cancel_claim_controller();
    rebind_ = RebindState{};
    rebind_.active = true;
    rebind_.is_gamepad = false;
    rebind_.player_slot = slot;
    rebind_.action = action;
}

void InputDriver::begin_rebind_gamepad(std::size_t slot, ControlAction action, bool add_secondary) noexcept {
    if (slot >= sim::kMaxPlayers ||
        gamepad_action_mask(controls_.profiles[slot].gamepad, action) == nullptr) {
        return;
    }
    cancel_claim_controller();
    int gp_slot = -1;
    if (slots_[slot].kind == InputSourceKind::Gamepad &&
        slots_[slot].gamepad_slot >= 0 &&
        slot_table_.is_connected(static_cast<std::size_t>(slots_[slot].gamepad_slot))) {
        gp_slot = slots_[slot].gamepad_slot;
    } else {
        gp_slot = slot_table_.first_connected_slot();
    }
    if (gp_slot < 0 || static_cast<std::size_t>(gp_slot) >= handles_.size() ||
        handles_[static_cast<std::size_t>(gp_slot)] == nullptr ||
        virtual_pad_[static_cast<std::size_t>(gp_slot)]) {
        cancel_rebind();
        return;
    }

    rebind_ = RebindState{};
    rebind_.active = true;
    rebind_.is_gamepad = true;
    rebind_.add_secondary = add_secondary;
    rebind_.player_slot = slot;
    rebind_.gamepad_slot = gp_slot;
    rebind_.action = action;
    // Snapshot currently held buttons so capture waits for a fresh press!
    rebind_.prev_gamepad_mask = poll_gamepad_state(handles_[static_cast<std::size_t>(gp_slot)]).buttons;
}

void InputDriver::cancel_rebind() noexcept {
    rebind_ = RebindState{};
}

bool InputDriver::is_rebinding_action(
    std::size_t slot, ControlAction action, bool is_gamepad, bool add_secondary) const noexcept {
    return rebind_.active &&
           rebind_.player_slot == slot &&
           rebind_.action == action &&
           rebind_.is_gamepad == is_gamepad &&
           (!is_gamepad || rebind_.add_secondary == add_secondary);
}

std::string InputDriver::rebind_status_text() const {
    if (!rebind_.active) {
        return {};
    }
    const std::string p_lbl = "P" + std::to_string(rebind_.player_slot + 1u);
    const std::string act_lbl = control_action_name(rebind_.action);
    if (!rebind_.is_gamepad) {
        return p_lbl + ": Press key for " + act_lbl + " (Esc cancels)...";
    }
    const std::string mode = rebind_.add_secondary ? " (+Alt)" : "";
    return p_lbl + " (GP" + std::to_string(rebind_.gamepad_slot) + "): Press button for " +
           act_lbl + mode + " (Esc cancels)...";
}

bool InputDriver::consume_controls_dirty() noexcept {
    const bool dirty = controls_dirty_;
    controls_dirty_ = false;
    return dirty;
}

void InputDriver::apply_keyboard_swallow(sim::KeyboardState& kb, bool keyboard_suppressed) noexcept {
    if (swallow_key_ == sim::KeyCode::None) {
        return;
    }
    if (kb.is_down(swallow_key_)) {
        kb.set(swallow_key_, false);
    } else if (!keyboard_suppressed) {
        swallow_key_ = sim::KeyCode::None;
    }
}

void InputDriver::update_gamepad_swallow(int gp_slot, uint16_t curr_buttons) noexcept {
    if (swallow_gamepad_slot_ >= 0 && swallow_gamepad_bit_ != 0u && gp_slot == swallow_gamepad_slot_) {
        if ((curr_buttons & swallow_gamepad_bit_) == 0u) {
            swallow_gamepad_slot_ = -1;
            swallow_gamepad_bit_ = 0u;
        }
    }
    if (gp_slot >= 0 && static_cast<std::size_t>(gp_slot) < GamepadSlotTable::kMaxSlots) {
        uint16_t& m = menu_swallow_masks_[static_cast<std::size_t>(gp_slot)];
        m = static_cast<uint16_t>(m & curr_buttons);
    }
}

void InputDriver::apply_gamepad_swallow(int gp_slot, sim::GamepadState& gs) const noexcept {
    if (swallow_gamepad_slot_ >= 0 && swallow_gamepad_bit_ != 0u && gp_slot == swallow_gamepad_slot_) {
        gs.buttons = static_cast<uint16_t>(gs.buttons & static_cast<uint16_t>(~swallow_gamepad_bit_));
    }
    if (gp_slot >= 0 && static_cast<std::size_t>(gp_slot) < GamepadSlotTable::kMaxSlots) {
        const uint16_t m = menu_swallow_masks_[static_cast<std::size_t>(gp_slot)];
        if (m != 0u) {
            gs.buttons = static_cast<uint16_t>(gs.buttons & static_cast<uint16_t>(~m));
        }
    }
}

void InputDriver::arm_gamepad_swallow_for_test(int gp_slot, uint16_t bit) noexcept {
    swallow_gamepad_slot_ = gp_slot;
    swallow_gamepad_bit_ = bit;
}

void InputDriver::arm_menu_exit_gamepad_swallow(int gp_slot, uint16_t held_mask) noexcept {
    if (gp_slot >= 0 && static_cast<std::size_t>(gp_slot) < GamepadSlotTable::kMaxSlots) {
        menu_swallow_masks_[static_cast<std::size_t>(gp_slot)] =
            static_cast<uint16_t>(menu_swallow_masks_[static_cast<std::size_t>(gp_slot)] | held_mask);
    }
}

void InputDriver::arm_menu_exit_gamepad_swallow_for_player_slot(
    std::size_t player_slot,
    uint16_t held_mask) noexcept {
    if (player_slot >= sim::kMaxPlayers) {
        return;
    }
    const PlayerInputSlot& slot = slots_[player_slot];
    if (slot.kind == InputSourceKind::Gamepad) {
        arm_menu_exit_gamepad_swallow(slot.gamepad_slot, held_mask);
    }
}

void InputDriver::swallow_held_gamepad_buttons_for_gp_slot(int gp_slot) noexcept {
    if (gp_slot < 0 || static_cast<std::size_t>(gp_slot) >= GamepadSlotTable::kMaxSlots) {
        return;
    }
    const std::size_t g = static_cast<std::size_t>(gp_slot);
    if (slot_table_.is_connected(g) && handles_[g] != nullptr && !virtual_pad_[g]) {
        const uint16_t held = poll_gamepad_state(handles_[g]).buttons;
        menu_swallow_masks_[g] = static_cast<uint16_t>(menu_swallow_masks_[g] | held);
    } else if (!slot_table_.is_connected(g)) {
        menu_swallow_masks_[g] = 0u;
    }
}

void InputDriver::swallow_held_gamepad_buttons_for_player_slot(std::size_t player_slot) noexcept {
    if (player_slot >= sim::kMaxPlayers) {
        return;
    }
    const PlayerInputSlot& slot = slots_[player_slot];
    if (slot.kind == InputSourceKind::Gamepad) {
        swallow_held_gamepad_buttons_for_gp_slot(slot.gamepad_slot);
    }
}

void InputDriver::swallow_all_held_gamepad_buttons() noexcept {
    for (std::size_t g = 0u; g < GamepadSlotTable::kMaxSlots; ++g) {
        swallow_held_gamepad_buttons_for_gp_slot(static_cast<int>(g));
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

    set_if(SDL_SCANCODE_0, sim::KeyCode::Digit0);
    set_if(SDL_SCANCODE_1, sim::KeyCode::Digit1);
    set_if(SDL_SCANCODE_2, sim::KeyCode::Digit2);
    set_if(SDL_SCANCODE_3, sim::KeyCode::Digit3);
    set_if(SDL_SCANCODE_4, sim::KeyCode::Digit4);
    set_if(SDL_SCANCODE_5, sim::KeyCode::Digit5);
    set_if(SDL_SCANCODE_6, sim::KeyCode::Digit6);
    set_if(SDL_SCANCODE_7, sim::KeyCode::Digit7);
    set_if(SDL_SCANCODE_8, sim::KeyCode::Digit8);
    set_if(SDL_SCANCODE_9, sim::KeyCode::Digit9);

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

void InputDriver::assign_slot_gamepad(std::size_t player_slot, int gp_slot) noexcept {
    if (player_slot >= sim::kMaxPlayers || gp_slot < 0 ||
        static_cast<std::size_t>(gp_slot) >= GamepadSlotTable::kMaxSlots) {
        return;
    }
    const InputSourceKind prev_kind = slots_[player_slot].kind;
    const int prev_gp = slots_[player_slot].gamepad_slot;
    const bool can_swap_prev =
        (prev_kind == InputSourceKind::Gamepad &&
         prev_gp != gp_slot &&
         prev_gp >= 0 &&
         slot_table_.is_connected(static_cast<std::size_t>(prev_gp)));

    for (std::size_t j = 0u; j < sim::kMaxPlayers; ++j) {
        if (j == player_slot) {
            continue;
        }
        if (slots_[j].kind == InputSourceKind::Gamepad && slots_[j].gamepad_slot == gp_slot) {
            if (can_swap_prev) {
                slots_[j].gamepad_slot = prev_gp;
            } else {
                slots_[j].kind = InputSourceKind::None;
                slots_[j].gamepad_slot = 0;
            }
            slot_manual_[j] = true;
            sync_slot_tap_jump(j);
        }
    }

    slots_[player_slot].kind = InputSourceKind::Gamepad;
    slots_[player_slot].gamepad_slot = gp_slot;
    slot_manual_[player_slot] = true;
    sync_slot_tap_jump(player_slot);
}

void InputDriver::assign_slot_source(std::size_t player_slot, InputSourceKind kind, int gp_slot) noexcept {
    if (player_slot >= sim::kMaxPlayers) {
        return;
    }
    if (kind == InputSourceKind::Gamepad) {
        assign_slot_gamepad(player_slot, gp_slot);
        return;
    }
    slots_[player_slot].kind = kind;
    slots_[player_slot].gamepad_slot = 0;
    slot_manual_[player_slot] = true;
    sync_slot_tap_jump(player_slot);
}

void InputDriver::begin_claim_controller_for_slot(std::size_t player_slot) noexcept {
    if (player_slot >= sim::kMaxPlayers) {
        return;
    }
    cancel_rebind();
    claim_baseline_masks_.fill(0u);
    for (std::size_t g = 0u; g < GamepadSlotTable::kMaxSlots; ++g) {
        if (slot_table_.is_connected(g) && handles_[g] != nullptr) {
            claim_baseline_masks_[g] = poll_gamepad_state(handles_[g]).buttons;
        }
    }
    claim_active_ = true;
    claim_target_slot_ = player_slot;
}

void InputDriver::cancel_claim_controller() noexcept {
    claim_active_ = false;
    claim_baseline_masks_.fill(0u);
}

int InputDriver::find_gamepad_slot_by_instance_id(uint32_t id) const noexcept {
    for (std::size_t g = 0u; g < GamepadSlotTable::kMaxSlots; ++g) {
        if (slot_table_.is_connected(g) && slot_table_.instance_id(g) == id) {
            return static_cast<int>(g);
        }
    }
    return -1;
}

int InputDriver::resolve_player_slot_for_gamepad(int gp_slot) const noexcept {
    if (gp_slot < 0) {
        return -1;
    }
    for (std::size_t i = 0u; i < sim::kMaxPlayers; ++i) {
        if (slots_[i].kind == InputSourceKind::Gamepad && slots_[i].gamepad_slot == gp_slot) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

void InputDriver::complete_claim_with_gamepad(int gp_slot, uint16_t curr_mask) noexcept {
    if (gp_slot < 0 || static_cast<std::size_t>(gp_slot) >= GamepadSlotTable::kMaxSlots) {
        cancel_claim_controller();
        return;
    }
    assign_slot_gamepad(claim_target_slot_, gp_slot);
    if (curr_mask != 0u) {
        arm_menu_exit_gamepad_swallow(gp_slot, curr_mask);
        if ((curr_mask & sim::gamepad_bit(sim::GamepadButton::Start)) != 0u) {
            prev_gp_start_[static_cast<std::size_t>(gp_slot)] = true;
        }
        if ((curr_mask & sim::gamepad_bit(sim::GamepadButton::East)) != 0u) {
            prev_gp_cancel_[static_cast<std::size_t>(gp_slot)] = true;
        }
    }
    cancel_claim_controller();
}

int InputDriver::register_virtual_gamepad_for_test(uint32_t instance_id, const std::string& name) {
    return slot_table_.add_device(instance_id, name);
}

void InputDriver::set_virtual_gamepad_handle_for_test(int gp_slot, SDL_Gamepad* handle) noexcept {
    if (gp_slot < 0 || static_cast<std::size_t>(gp_slot) >= GamepadSlotTable::kMaxSlots) {
        return;
    }
    const std::size_t gidx = static_cast<std::size_t>(gp_slot);
    if (!slot_table_.is_connected(gidx)) {
        return;
    }
    if (handles_[gidx] != nullptr && !virtual_pad_[gidx]) {
        SDL_CloseGamepad(handles_[gidx]);
    }
    handles_[gidx] = handle;
    virtual_pad_[gidx] = (handle != nullptr);
}

void InputDriver::inject_gamepad_button_for_claim_test(int gp_slot, uint16_t button_mask) noexcept {
    if (!claim_active_ || gp_slot < 0 ||
        static_cast<std::size_t>(gp_slot) >= GamepadSlotTable::kMaxSlots ||
        !slot_table_.is_connected(static_cast<std::size_t>(gp_slot))) {
        return;
    }
    const std::size_t gidx = static_cast<std::size_t>(gp_slot);
    const uint16_t fresh =
        static_cast<uint16_t>(button_mask & static_cast<uint16_t>(~claim_baseline_masks_[gidx]));
    claim_baseline_masks_[gidx] = button_mask;
    if (fresh != 0u) {
        complete_claim_with_gamepad(gp_slot, button_mask);
    }
}

void InputDriver::inject_gamepad_cancel_for_test(int gp_slot) noexcept {
    if (gp_slot < 0 ||
        static_cast<std::size_t>(gp_slot) >= GamepadSlotTable::kMaxSlots ||
        !slot_table_.is_connected(static_cast<std::size_t>(gp_slot))) {
        return;
    }
    if (!rebind_.active && !claim_active_) {
        pending_cancel_press_ = true;
        pending_cancel_gp_slot_ = gp_slot;
    }
}

sim::FrameInputs InputDriver::poll_frame_inputs(
    bool suppress_keyboard,
    uint8_t suppressed_slot_mask) {
    for (std::size_t g = 0u; g < GamepadSlotTable::kMaxSlots; ++g) {
        SDL_Gamepad* h = handles_[g];
        const bool connected = slot_table_.is_connected(g) && h != nullptr && !virtual_pad_[g];
        const bool start_down = connected && SDL_GetGamepadButton(h, SDL_GAMEPAD_BUTTON_START);
        const bool cancel_down = connected && SDL_GetGamepadButton(h, SDL_GAMEPAD_BUTTON_EAST);
        if (!rebind_.active && !claim_active_ && start_down && !prev_gp_start_[g]) {
            pending_start_press_ = true;
            pending_start_gp_slot_ = static_cast<int>(g);
        }
        prev_gp_start_[g] = start_down;
        if (!rebind_.active && !claim_active_ && cancel_down && !prev_gp_cancel_[g]) {
            pending_cancel_press_ = true;
            pending_cancel_gp_slot_ = static_cast<int>(g);
        }
        prev_gp_cancel_[g] = cancel_down;
    }

    if (claim_active_) {
        for (std::size_t g = 0u; g < GamepadSlotTable::kMaxSlots; ++g) {
            if (!slot_table_.is_connected(g) || handles_[g] == nullptr || virtual_pad_[g]) {
                continue;
            }
            const uint16_t curr_mask = poll_gamepad_state(handles_[g]).buttons;
            const uint16_t fresh =
                static_cast<uint16_t>(curr_mask & static_cast<uint16_t>(~claim_baseline_masks_[g]));
            claim_baseline_masks_[g] = curr_mask;
            if (fresh != 0u) {
                complete_claim_with_gamepad(static_cast<int>(g), curr_mask);
                break;
            }
        }
        return sim::FrameInputs{};
    }

    if (rebind_.active) {
        if (rebind_.is_gamepad) {
            if (rebind_.gamepad_slot < 0 ||
                static_cast<std::size_t>(rebind_.gamepad_slot) >= GamepadSlotTable::kMaxSlots ||
                !slot_table_.is_connected(static_cast<std::size_t>(rebind_.gamepad_slot)) ||
                handles_[static_cast<std::size_t>(rebind_.gamepad_slot)] == nullptr ||
                virtual_pad_[static_cast<std::size_t>(rebind_.gamepad_slot)]) {
                cancel_rebind();
            } else {
                const uint16_t curr_mask =
                    poll_gamepad_state(handles_[static_cast<std::size_t>(rebind_.gamepad_slot)]).buttons;
                const uint16_t fresh = find_fresh_bindable_gamepad_button(rebind_.prev_gamepad_mask, curr_mask);
                rebind_.prev_gamepad_mask = curr_mask;
                if (fresh != 0u && rebind_.player_slot < sim::kMaxPlayers) {
                    uint16_t* dst = gamepad_action_mask(
                        controls_.profiles[rebind_.player_slot].gamepad, rebind_.action);
                    if (dst != nullptr) {
                        *dst = rebind_.add_secondary ? static_cast<uint16_t>(*dst | fresh) : fresh;
                        controls_dirty_ = true;
                        swallow_gamepad_slot_ = rebind_.gamepad_slot;
                        swallow_gamepad_bit_ = fresh;
                    }
                    cancel_rebind();
                }
            }
        }
        return sim::FrameInputs{};
    }

    // Poll physical keyboard when needed to track swallow-until-release even across ImGui focus
    sim::KeyboardState raw_kb =
        (!suppress_keyboard || swallow_key_ != sim::KeyCode::None)
            ? poll_keyboard_state()
            : sim::KeyboardState{};
    apply_keyboard_swallow(raw_kb, false);
    const sim::KeyboardState kb = suppress_keyboard ? sim::KeyboardState{} : raw_kb;

    for (std::size_t g = 0u; g < GamepadSlotTable::kMaxSlots; ++g) {
        const bool need_update =
            (swallow_gamepad_slot_ == static_cast<int>(g) && swallow_gamepad_bit_ != 0u) ||
            (menu_swallow_masks_[g] != 0u);
        if (!need_update) {
            continue;
        }
        if (!slot_table_.is_connected(g) || handles_[g] == nullptr || virtual_pad_[g]) {
            if (swallow_gamepad_slot_ == static_cast<int>(g)) {
                swallow_gamepad_slot_ = -1;
                swallow_gamepad_bit_ = 0u;
            }
            menu_swallow_masks_[g] = 0u;
        } else {
            update_gamepad_swallow(static_cast<int>(g), poll_gamepad_state(handles_[g]).buttons);
        }
    }

    sim::FrameInputs out{};
    for (std::size_t i = 0; i < sim::kMaxPlayers; ++i) {
        if ((suppressed_slot_mask & static_cast<uint8_t>(1u << i)) != 0u) {
            out.players[i] = sim::PlayerInput{};
            continue;
        }
        const PlayerInputSlot& slot = slots_[i];
        switch (slot.kind) {
            case InputSourceKind::KeyboardP1:
            case InputSourceKind::KeyboardP2: {
                out.players[i] = sim::map_keyboard_to_input(kb, controls_.profiles[i].keyboard);
                break;
            }
            case InputSourceKind::Gamepad: {
                if (slot.gamepad_slot >= 0 &&
                    static_cast<std::size_t>(slot.gamepad_slot) < GamepadSlotTable::kMaxSlots &&
                    slot_table_.is_connected(static_cast<std::size_t>(slot.gamepad_slot)) &&
                    !virtual_pad_[static_cast<std::size_t>(slot.gamepad_slot)]) {
                    sim::GamepadState gs =
                        poll_gamepad_state(handles_[static_cast<std::size_t>(slot.gamepad_slot)]);
                    apply_gamepad_swallow(slot.gamepad_slot, gs);
                    out.players[i] = sim::map_gamepad_to_input(gs, controls_.profiles[i].gamepad);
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

bool InputDriver::consume_start_pressed_owner(int& out_player_slot, int& out_gp_slot) noexcept {
    if (!pending_start_press_) {
        out_player_slot = -1;
        out_gp_slot = -1;
        return false;
    }
    const int gp = pending_start_gp_slot_;
    pending_start_press_ = false;
    pending_start_gp_slot_ = -1;
    out_gp_slot = gp;
    out_player_slot = resolve_player_slot_for_gamepad(gp);
    return true;
}

bool InputDriver::consume_start_pressed() noexcept {
    int p = -1;
    int g = -1;
    return consume_start_pressed_owner(p, g);
}

bool InputDriver::consume_gamepad_cancel_pressed_owner(int& out_player_slot, int& out_gp_slot) noexcept {
    if (!pending_cancel_press_) {
        out_player_slot = -1;
        out_gp_slot = -1;
        return false;
    }
    const int gp = pending_cancel_gp_slot_;
    pending_cancel_press_ = false;
    pending_cancel_gp_slot_ = -1;
    out_gp_slot = gp;
    out_player_slot = resolve_player_slot_for_gamepad(gp);
    return true;
}

bool InputDriver::consume_gamepad_cancel_pressed() noexcept {
    int p = -1;
    int g = -1;
    return consume_gamepad_cancel_pressed_owner(p, g);
}

int InputDriver::find_player_slot_for_gamepad(int gp_slot) const noexcept {
    return resolve_player_slot_for_gamepad(gp_slot);
}

int InputDriver::consume_newly_connected_gp_slot() noexcept {
    for (std::size_t g = 0u; g < GamepadSlotTable::kMaxSlots; ++g) {
        const uint8_t bit = static_cast<uint8_t>(1u << g);
        if ((newly_connected_gp_mask_ & bit) != 0u) {
            newly_connected_gp_mask_ = static_cast<uint8_t>(newly_connected_gp_mask_ & static_cast<uint8_t>(~bit));
            if (slot_table_.is_connected(g)) {
                return static_cast<int>(g);
            }
        }
    }
    return -1;
}

void InputDriver::inject_virtual_couch_state_for_test(
    int gp_slot,
    uint16_t couch_btn_mask,
    int8_t stick_x) noexcept {
    if (gp_slot < 0 || static_cast<std::size_t>(gp_slot) >= GamepadSlotTable::kMaxSlots) {
        return;
    }
    const std::size_t g = static_cast<std::size_t>(gp_slot);
    virtual_couch_active_[g] = true;
    virtual_couch_buttons_[g] = couch_btn_mask;
    virtual_couch_stick_x_[g] = stick_x;
}

void InputDriver::reset_couch_lobby_latches() noexcept {
    for (std::size_t g = 0u; g < GamepadSlotTable::kMaxSlots; ++g) {
        uint16_t curr_mask = 0u;
        float stick_x_norm = 0.0f;
        if (slot_table_.is_connected(g)) {
            if (virtual_couch_active_[g]) {
                curr_mask = virtual_couch_buttons_[g];
                stick_x_norm = std::clamp(
                    static_cast<float>(virtual_couch_stick_x_[g]) / 127.0f, -1.0f, 1.0f);
            } else if (handles_[g] != nullptr && !virtual_pad_[g]) {
                curr_mask = read_sdl_couch_buttons(handles_[g]);
                stick_x_norm = std::clamp(
                    static_cast<float>(SDL_GetGamepadAxis(handles_[g], SDL_GAMEPAD_AXIS_LEFTX)) / 32767.0f,
                    -1.0f, 1.0f);
            }
        }
        prev_couch_buttons_[g] = curr_mask;
        if (stick_x_norm >= kCouchStickEnterThreshold) {
            couch_stick_dir_latched_[g] = 1;
        } else if (stick_x_norm <= -kCouchStickEnterThreshold) {
            couch_stick_dir_latched_[g] = -1;
        } else {
            couch_stick_dir_latched_[g] = 0;
        }
    }
}

void InputDriver::reset_potg_skip_latches() noexcept {
    for (std::size_t g = 0u; g < GamepadSlotTable::kMaxSlots; ++g) {
        uint16_t curr_mask = 0u;
        if (slot_table_.is_connected(g)) {
            if (virtual_couch_active_[g]) {
                curr_mask = virtual_couch_buttons_[g];
            } else if (handles_[g] != nullptr && !virtual_pad_[g]) {
                curr_mask = read_sdl_couch_buttons(handles_[g]);
            }
        }
        prev_potg_skip_buttons_[g] = static_cast<uint16_t>(curr_mask & kPotgSkipButtonMask);
    }
}

bool InputDriver::consume_potg_skip_pressed() noexcept {
    bool triggered = false;
    for (std::size_t g = 0u; g < GamepadSlotTable::kMaxSlots; ++g) {
        if (!slot_table_.is_connected(g)) {
            prev_potg_skip_buttons_[g] = 0u;
            continue;
        }
        const bool use_virtual = virtual_couch_active_[g];
        SDL_Gamepad* h = handles_[g];
        if (!use_virtual && (h == nullptr || virtual_pad_[g])) {
            prev_potg_skip_buttons_[g] = 0u;
            continue;
        }
        const uint16_t raw_mask = use_virtual ? virtual_couch_buttons_[g] : read_sdl_couch_buttons(h);
        const uint16_t curr_mask = static_cast<uint16_t>(raw_mask & kPotgSkipButtonMask);
        const uint16_t fresh =
            static_cast<uint16_t>(curr_mask & static_cast<uint16_t>(~prev_potg_skip_buttons_[g]));
        prev_potg_skip_buttons_[g] = curr_mask;
        if (fresh != 0u) {
            triggered = true;
        }
    }
    return triggered;
}

bool InputDriver::has_any_menu_swallowed_button() const noexcept {
    for (uint16_t m : menu_swallow_masks_) {
        if (m != 0u) {
            return true;
        }
    }
    return false;
}

bool InputDriver::has_any_potg_skip_swallowed_button() const noexcept {
    const uint16_t skip_mask = static_cast<uint16_t>(
        sim::gamepad_bit(sim::GamepadButton::South) |
        sim::gamepad_bit(sim::GamepadButton::East) |
        sim::gamepad_bit(sim::GamepadButton::Start));
    for (uint16_t m : menu_swallow_masks_) {
        if ((m & skip_mask) != 0u) {
            return true;
        }
    }
    return false;
}

std::array<CouchPadAction, GamepadSlotTable::kMaxSlots> InputDriver::poll_couch_lobby_actions() noexcept {
    std::array<CouchPadAction, GamepadSlotTable::kMaxSlots> out{};
    for (std::size_t g = 0u; g < GamepadSlotTable::kMaxSlots; ++g) {
        if (!slot_table_.is_connected(g)) {
            prev_couch_buttons_[g] = 0u;
            couch_stick_dir_latched_[g] = 0;
            continue;
        }
        const bool use_virtual = virtual_couch_active_[g];
        SDL_Gamepad* h = handles_[g];
        if (!use_virtual && (h == nullptr || virtual_pad_[g])) {
            prev_couch_buttons_[g] = 0u;
            couch_stick_dir_latched_[g] = 0;
            continue;
        }

        uint16_t curr_mask = 0u;
        float stick_x_norm = 0.0f;
        if (use_virtual) {
            curr_mask = virtual_couch_buttons_[g];
            stick_x_norm = std::clamp(static_cast<float>(virtual_couch_stick_x_[g]) / 127.0f, -1.0f, 1.0f);
        } else {
            curr_mask = read_sdl_couch_buttons(h);
            stick_x_norm = std::clamp(
                static_cast<float>(SDL_GetGamepadAxis(h, SDL_GAMEPAD_AXIS_LEFTX)) / 32767.0f,
                -1.0f, 1.0f);
        }

        const uint16_t fresh = static_cast<uint16_t>(curr_mask & static_cast<uint16_t>(~prev_couch_buttons_[g]));
        prev_couch_buttons_[g] = curr_mask;

        int8_t stick_edge = 0;
        if (couch_stick_dir_latched_[g] == 0) {
            if (stick_x_norm >= kCouchStickEnterThreshold) {
                couch_stick_dir_latched_[g] = 1;
                stick_edge = 1;
            } else if (stick_x_norm <= -kCouchStickEnterThreshold) {
                couch_stick_dir_latched_[g] = -1;
                stick_edge = -1;
            }
        } else if (std::fabs(stick_x_norm) <= kCouchStickExitThreshold) {
            couch_stick_dir_latched_[g] = 0;
        }

        CouchPadAction act{};
        act.gp_slot = static_cast<int>(g);
        act.assigned_player_slot = resolve_player_slot_for_gamepad(static_cast<int>(g));
        act.confirm_or_join = (fresh & kCouchBtnSouth) != 0u;
        act.start_pressed = (fresh & kCouchBtnStart) != 0u;

        if (act.assigned_player_slot >= 0) {
            act.cycle_color = (fresh & kCouchBtnNorth) != 0u;
            act.toggle_moves = (fresh & kCouchBtnWest) != 0u;
            act.back_or_unready = (fresh & kCouchBtnEast) != 0u;

            int delta = 0;
            if (act.assigned_player_slot == 0) {
                // P1 keeps D-Pad & stick dedicated to ImGui navigation; bumpers cycle P1 fighter.
                if ((fresh & kCouchBtnRB) != 0u) ++delta;
                if ((fresh & kCouchBtnLB) != 0u) --delta;
            } else {
                if ((fresh & (kCouchBtnRB | kCouchBtnDRight)) != 0u || stick_edge > 0) ++delta;
                if ((fresh & (kCouchBtnLB | kCouchBtnDLeft)) != 0u || stick_edge < 0) --delta;
            }
            act.fighter_delta = static_cast<int8_t>(std::clamp(delta, -1, 1));
        }

        out[g] = act;
    }
    return out;
}

bool InputDriver::trigger_test_rumble() noexcept {
    if (!controls_.rumble_enabled) {
        return false;
    }
    bool rumbled = false;
    for (std::size_t g = 0u; g < GamepadSlotTable::kMaxSlots; ++g) {
        if (slot_table_.is_connected(g) && handles_[g] != nullptr && !virtual_pad_[g]) {
            if (SDL_RumbleGamepad(handles_[g], 28000u, 34000u, 160u)) {
                rumbled = true;
            }
        }
    }
    return rumbled;
}

void InputDriver::stop_all_rumble() noexcept {
    for (std::size_t g = 0u; g < handles_.size(); ++g) {
        if (handles_[g] != nullptr && !virtual_pad_[g]) {
            (void)SDL_RumbleGamepad(handles_[g], 0u, 0u, 0u);
        }
    }
}

void InputDriver::apply_rumble_events(
    const RumbleFrameEvents& events,
    SessionMode mode,
    uint8_t local_online_slot) noexcept {
    if (!controls_.rumble_enabled) {
        return;
    }

    std::array<RumblePulse, GamepadSlotTable::kMaxSlots> per_pad{};
    auto queue_for_input_slot = [&](std::size_t input_slot_idx, const RumblePulse& pulse) noexcept {
        if (pulse.duration_ms == 0u || (pulse.low_freq == 0u && pulse.high_freq == 0u)) {
            return;
        }
        if (input_slot_idx >= sim::kMaxPlayers) {
            return;
        }
        const PlayerInputSlot& slot = slots_[input_slot_idx];
        if (slot.kind != InputSourceKind::Gamepad || slot.gamepad_slot < 0) {
            return;
        }
        const std::size_t gidx = static_cast<std::size_t>(slot.gamepad_slot);
        if (gidx >= GamepadSlotTable::kMaxSlots || !slot_table_.is_connected(gidx) ||
            handles_[gidx] == nullptr || virtual_pad_[gidx]) {
            return;
        }
        RumblePulse& dst = per_pad[gidx];
        dst.low_freq = std::max(dst.low_freq, pulse.low_freq);
        dst.high_freq = std::max(dst.high_freq, pulse.high_freq);
        dst.duration_ms = std::max(dst.duration_ms, pulse.duration_ms);
    };

    if (mode == SessionMode::OnlineMatch) {
        if (static_cast<std::size_t>(local_online_slot) < sim::kMaxPlayers) {
            queue_for_input_slot(0u, events.pulses[static_cast<std::size_t>(local_online_slot)]);
        }
    } else {
        for (std::size_t p = 0u; p < sim::kMaxPlayers; ++p) {
            queue_for_input_slot(p, events.pulses[p]);
        }
    }

    for (std::size_t g = 0u; g < GamepadSlotTable::kMaxSlots; ++g) {
        const RumblePulse& p = per_pad[g];
        if (p.duration_ms > 0u && (p.low_freq > 0u || p.high_freq > 0u) &&
            handles_[g] != nullptr && !virtual_pad_[g]) {
            (void)SDL_RumbleGamepad(handles_[g], p.low_freq, p.high_freq, p.duration_ms);
        }
    }
}

bool InputDriver::gamepad_instance_belongs_to_slot(
    uint32_t instance_id,
    std::size_t player_slot) const noexcept {
    if (player_slot >= sim::kMaxPlayers) {
        return false;
    }
    const PlayerInputSlot& slot = slots_[player_slot];
    if (slot.kind != InputSourceKind::Gamepad || slot.gamepad_slot < 0) {
        return false;
    }
    const std::size_t gp_slot = static_cast<std::size_t>(slot.gamepad_slot);
    if (gp_slot >= GamepadSlotTable::kMaxSlots || !slot_table_.is_connected(gp_slot)) {
        return false;
    }
    return slot_table_.instance_id(gp_slot) == instance_id;
}

int InputDriver::collect_imgui_gamepad_handles(
    bool non_pausing_local_start,
    std::size_t owner_slot,
    std::array<SDL_Gamepad*, GamepadSlotTable::kMaxSlots>& out_handles) const noexcept {
    out_handles.fill(nullptr);
    if (non_pausing_local_start) {
        if (owner_slot >= sim::kMaxPlayers) {
            return 0;
        }
        const PlayerInputSlot& slot = slots_[owner_slot];
        if (slot.kind != InputSourceKind::Gamepad || slot.gamepad_slot < 0) {
            return 0;
        }
        const std::size_t gp_slot = static_cast<std::size_t>(slot.gamepad_slot);
        if (gp_slot >= GamepadSlotTable::kMaxSlots ||
            !slot_table_.is_connected(gp_slot) ||
            handles_[gp_slot] == nullptr) {
            return 0;
        }
        out_handles[0] = handles_[gp_slot];
        return 1;
    }
    int count = 0;
    for (std::size_t g = 0u; g < GamepadSlotTable::kMaxSlots; ++g) {
        if (slot_table_.is_connected(g) && handles_[g] != nullptr) {
            out_handles[static_cast<std::size_t>(count++)] = handles_[g];
        }
    }
    return count;
}

NonPausingStartImGuiNavFlags resolve_non_pausing_start_imgui_nav_flags(
    bool filter_active,
    InputSourceKind owner_kind) noexcept {
    if (!filter_active) {
        return NonPausingStartImGuiNavFlags{true, true};
    }
    const bool owner_is_gamepad = (owner_kind == InputSourceKind::Gamepad);
    const bool owner_is_keyboard =
        (owner_kind == InputSourceKind::KeyboardP1 || owner_kind == InputSourceKind::KeyboardP2);
    return NonPausingStartImGuiNavFlags{
        /*enable_gamepad=*/!owner_is_keyboard,
        /*enable_keyboard=*/!owner_is_gamepad,
    };
}

bool should_forward_event_to_imgui_during_non_pausing_start(
    const SDL_Event& ev,
    const InputDriver& input,
    bool filter_active,
    std::size_t owner_slot,
    bool want_text_input) noexcept {
    if (!filter_active) {
        return true;
    }
    const InputSourceKind owner_kind =
        (owner_slot < sim::kMaxPlayers) ? input.slots()[owner_slot].kind : InputSourceKind::None;
    switch (ev.type) {
        case SDL_EVENT_GAMEPAD_AXIS_MOTION:
            return owner_kind == InputSourceKind::Gamepad &&
                   input.gamepad_instance_belongs_to_slot(static_cast<uint32_t>(ev.gaxis.which), owner_slot);
        case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        case SDL_EVENT_GAMEPAD_BUTTON_UP:
            return owner_kind == InputSourceKind::Gamepad &&
                   input.gamepad_instance_belongs_to_slot(static_cast<uint32_t>(ev.gbutton.which), owner_slot);
        case SDL_EVENT_GAMEPAD_TOUCHPAD_DOWN:
        case SDL_EVENT_GAMEPAD_TOUCHPAD_MOTION:
        case SDL_EVENT_GAMEPAD_TOUCHPAD_UP:
            return owner_kind == InputSourceKind::Gamepad &&
                   input.gamepad_instance_belongs_to_slot(static_cast<uint32_t>(ev.gtouchpad.which), owner_slot);
        case SDL_EVENT_KEY_DOWN:
        case SDL_EVENT_KEY_UP:
            return want_text_input || (owner_kind != InputSourceKind::Gamepad);
        default:
            return true;
    }
}

bool should_forward_event_to_imgui_during_local_setup(
    const SDL_Event& ev,
    const InputDriver& input,
    bool local_setup_active,
    bool want_text_input) noexcept {
    (void)want_text_input;
    if (!local_setup_active) {
        return true;
    }
    const bool p1_is_gamepad = (input.slots()[0].kind == InputSourceKind::Gamepad);
    switch (ev.type) {
        case SDL_EVENT_GAMEPAD_AXIS_MOTION:
            return p1_is_gamepad &&
                   input.gamepad_instance_belongs_to_slot(static_cast<uint32_t>(ev.gaxis.which), 0u);
        case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        case SDL_EVENT_GAMEPAD_BUTTON_UP:
            return p1_is_gamepad &&
                   input.gamepad_instance_belongs_to_slot(static_cast<uint32_t>(ev.gbutton.which), 0u);
        case SDL_EVENT_GAMEPAD_TOUCHPAD_DOWN:
        case SDL_EVENT_GAMEPAD_TOUCHPAD_MOTION:
        case SDL_EVENT_GAMEPAD_TOUCHPAD_UP:
            return p1_is_gamepad &&
                   input.gamepad_instance_belongs_to_slot(static_cast<uint32_t>(ev.gtouchpad.which), 0u);
        default:
            return true;
    }
}

bool auto_assign_gamepad_to_local_lobby(
    InputDriver& input,
    int gp_slot,
    int& local_player_count,
    std::array<bool, sim::kMaxPlayers>& local_player_ready) noexcept {
    if (gp_slot < 0 || static_cast<std::size_t>(gp_slot) >= GamepadSlotTable::kMaxSlots) {
        return false;
    }
    if (!input.is_gamepad_slot_connected(static_cast<std::size_t>(gp_slot))) {
        return false;
    }
    if (input.find_player_slot_for_gamepad(gp_slot) >= 0) {
        return false;
    }

    const int cur_count = std::clamp(local_player_count, 2, static_cast<int>(sim::kMaxPlayers));
    local_player_count = cur_count;

    auto& slots = input.slots();
    int target_slot = -1;
    for (int i = 0; i < cur_count; ++i) {
        const InputSourceKind k = slots[static_cast<std::size_t>(i)].kind;
        if (k == InputSourceKind::None || k == InputSourceKind::Dummy) {
            target_slot = i;
            break;
        }
    }
    if (target_slot < 0 && cur_count < static_cast<int>(sim::kMaxPlayers)) {
        target_slot = cur_count;
        local_player_count = cur_count + 1;
    }
    if (target_slot < 0) {
        return false;
    }

    const std::size_t ts = static_cast<std::size_t>(target_slot);
    input.assign_slot_gamepad(ts, gp_slot);
    local_player_ready[ts] = false;
    return true;
}

CouchLobbyApplyResult apply_couch_lobby_actions(
    const std::array<CouchPadAction, GamepadSlotTable::kMaxSlots>& actions,
    InputDriver& input,
    int& local_player_count,
    std::array<sim::CharacterId, sim::kMaxPlayers>& roster,
    std::array<uint8_t, sim::kMaxPlayers>& local_color_slots,
    std::array<bool, sim::kMaxPlayers>& local_player_ready,
    bool& show_setup_move_list,
    uint8_t& move_list_owner_slot,
    sim::CharacterId& move_list_preview_char) noexcept {
    CouchLobbyApplyResult res{};
    local_player_count = std::clamp(local_player_count, 2, static_cast<int>(sim::kMaxPlayers));

    if (show_setup_move_list) {
        for (const CouchPadAction& act : actions) {
            if (act.gp_slot < 0 || act.assigned_player_slot < 0 ||
                act.assigned_player_slot >= static_cast<int>(sim::kMaxPlayers)) {
                continue;
            }
            const std::size_t ps = static_cast<std::size_t>(act.assigned_player_slot);
            if (act.toggle_moves) {
                if (ps == static_cast<std::size_t>(move_list_owner_slot)) {
                    show_setup_move_list = false;
                    res.opened_or_toggled_move_list = true;
                } else {
                    move_list_owner_slot = static_cast<uint8_t>(ps);
                    move_list_preview_char = roster[ps];
                    res.opened_or_toggled_move_list = true;
                    res.move_list_owner_slot = move_list_owner_slot;
                    res.move_list_char = move_list_preview_char;
                }
                break;
            }
            if (act.back_or_unready &&
                (ps == 0u || ps == static_cast<std::size_t>(move_list_owner_slot))) {
                show_setup_move_list = false;
                res.opened_or_toggled_move_list = true;
                break;
            }
        }
        return res;
    }

    for (const CouchPadAction& act : actions) {
        if (act.gp_slot < 0) {
            continue;
        }
        if (act.assigned_player_slot < 0) {
            if (act.confirm_or_join || act.start_pressed) {
                if (auto_assign_gamepad_to_local_lobby(input, act.gp_slot, local_player_count, local_player_ready)) {
                    res.roster_or_rules_changed = true;
                }
            }
            continue;
        }
        if (act.assigned_player_slot >= local_player_count) {
            continue;
        }

        const std::size_t ps = static_cast<std::size_t>(act.assigned_player_slot);
        if (act.toggle_moves) {
            show_setup_move_list = true;
            move_list_owner_slot = static_cast<uint8_t>(ps);
            move_list_preview_char = roster[ps];
            res.opened_or_toggled_move_list = true;
            res.move_list_owner_slot = move_list_owner_slot;
            res.move_list_char = move_list_preview_char;
            continue;
        }

        if (ps == 0u) {
            // P1 uses A for ImGui widgets, LB/RB for fighter, Y for color, Start for FIGHT!, B for Back.
            if (act.fighter_delta != 0) {
                roster[0] = cycle_builtin_fighter(roster[0], static_cast<int>(act.fighter_delta));
                res.roster_or_rules_changed = true;
            }
            if (act.cycle_color) {
                local_color_slots[0] = static_cast<uint8_t>((local_color_slots[0] + 1u) % sim::kMaxPlayers);
                res.colors_changed = true;
            }
            if (act.start_pressed) {
                int active_combatants = 0;
                for (int i = 0; i < local_player_count; ++i) {
                    const InputSourceKind k = input.slots()[static_cast<std::size_t>(i)].kind;
                    if (k != InputSourceKind::None && k != InputSourceKind::Dummy) {
                        ++active_combatants;
                    }
                }
                if (active_combatants >= 2) {
                    res.request_launch_fight = true;
                }
            }
            if (act.back_or_unready) {
                res.request_back_to_title = true;
            }
        } else {
            // P2..P6 soft-lock with A and unlock with B; B NEVER exits LocalSetup.
            if (local_player_ready[ps]) {
                if (act.back_or_unready) {
                    local_player_ready[ps] = false;
                }
            } else {
                if (act.fighter_delta != 0) {
                    roster[ps] = cycle_builtin_fighter(roster[ps], static_cast<int>(act.fighter_delta));
                    res.roster_or_rules_changed = true;
                }
                if (act.cycle_color) {
                    local_color_slots[ps] = static_cast<uint8_t>((local_color_slots[ps] + 1u) % sim::kMaxPlayers);
                    res.colors_changed = true;
                }
                if (act.confirm_or_join) {
                    local_player_ready[ps] = true;
                }
            }
        }
    }

    if (res.request_launch_fight) {
        res.request_back_to_title = false;
    }
    return res;
}

}  // namespace edgecase::app
