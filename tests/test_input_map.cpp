#include "sim/input.hpp"
#include "sim/input_map.hpp"
#include "tests/test_harness.hpp"

#include <cstdint>
#include <limits>

using namespace edgecase::sim;

EDGECASE_TEST(test_keyboard_defaults_socd_and_walk_modifier) {
    const KeyboardBinding p1 = default_keyboard_p1_binding();
    EXPECT_EQ(p1.tap_jump, static_cast<uint8_t>(0));
    EXPECT_EQ(p1.walk_stick_mag, static_cast<int8_t>(70));

    // Pressing W gives stick_y == 127 without setting TapJumpEnabled
    KeyboardState kb{};
    kb.set(KeyCode::W, true);
    PlayerInput in = map_keyboard_to_input(kb, p1);
    EXPECT_EQ(in.stick_y, static_cast<int8_t>(127));
    EXPECT_EQ(in.stick_x, static_cast<int8_t>(0));
    EXPECT_TRUE(!in.has_button(InputButton::TapJumpEnabled));
    EXPECT_TRUE(in.has_button(InputButton::Up));

    // SOCD neutralization: opposing directions cancel cleanly to 0
    kb.set(KeyCode::S, true);
    kb.set(KeyCode::A, true);
    kb.set(KeyCode::D, true);
    in = map_keyboard_to_input(kb, p1);
    EXPECT_EQ(in.stick_x, static_cast<int8_t>(0));
    EXPECT_EQ(in.stick_y, static_cast<int8_t>(0));

    // Walk modifier lowers stick magnitude for walk/tilt parity on keyboard
    kb = KeyboardState{};
    kb.set(KeyCode::D, true);
    kb.set(KeyCode::LeftShift, true);
    in = map_keyboard_to_input(kb, p1);
    EXPECT_EQ(in.stick_x, static_cast<int8_t>(70));
    kb.set(KeyCode::LeftShift, false);
    in = map_keyboard_to_input(kb, p1);
    EXPECT_EQ(in.stick_x, static_cast<int8_t>(127));

    // Action buttons: Space=Jump, J=Attack, K=Special, L=Shield, I=Grab, U=Taunt
    kb = KeyboardState{};
    kb.set(KeyCode::Space, true);
    kb.set(KeyCode::J, true);
    kb.set(KeyCode::K, true);
    kb.set(KeyCode::L, true);
    kb.set(KeyCode::I, true);
    kb.set(KeyCode::U, true);
    in = map_keyboard_to_input(kb, p1);
    EXPECT_TRUE(in.has_button(InputButton::Jump));
    EXPECT_TRUE(in.has_button(InputButton::Attack));
    EXPECT_TRUE(in.has_button(InputButton::Special));
    EXPECT_TRUE(in.has_button(InputButton::Shield));
    EXPECT_TRUE(in.has_button(InputButton::Grab));
    EXPECT_TRUE(in.has_button(InputButton::Taunt));

    // P2 default keyboard binding
    const KeyboardBinding p2 = default_keyboard_p2_binding();
    EXPECT_EQ(p2.tap_jump, static_cast<uint8_t>(0));
    kb = KeyboardState{};
    kb.set(KeyCode::ArrowRight, true);
    kb.set(KeyCode::Enter, true);
    in = map_keyboard_to_input(kb, p2);
    EXPECT_EQ(in.stick_x, static_cast<int8_t>(127));
    EXPECT_TRUE(in.has_button(InputButton::Jump));

    // Custom rebinding + opt-in tap_jump = 1 sets TapJumpEnabled
    KeyboardBinding custom = p1;
    custom.attack = KeyCode::Z;
    custom.tap_jump = 1;
    kb = KeyboardState{};
    kb.set(KeyCode::Z, true);
    in = map_keyboard_to_input(kb, custom);
    EXPECT_TRUE(in.has_button(InputButton::Attack));
    EXPECT_TRUE(in.has_button(InputButton::TapJumpEnabled));

    // Out-of-range KeyCode is bounds-checked safely
    kb.set(static_cast<KeyCode>(999), true);
    EXPECT_TRUE(!kb.is_down(static_cast<KeyCode>(999)));
}

EDGECASE_TEST(test_gamepad_defaults_deadzone_invert_and_dpad) {
    const GamepadBinding gp = default_gamepad_binding();
    EXPECT_EQ(gp.tap_jump, static_cast<uint8_t>(1));
    EXPECT_EQ(gp.dpad_as_stick, static_cast<uint8_t>(1));

    // Neutral stick inside deadzone -> (0, 0) with TapJumpEnabled set
    GamepadState st{};
    st.left_stick_x = 3000;
    st.left_stick_y = -3000;
    PlayerInput in = map_gamepad_to_input(st, gp);
    EXPECT_EQ(in.stick_x, static_cast<int8_t>(0));
    EXPECT_EQ(in.stick_y, static_cast<int8_t>(0));
    EXPECT_TRUE(in.has_button(InputButton::TapJumpEnabled));

    // Mid deflection rescales smoothly into (0, 127)
    st = GamepadState{};
    st.left_stick_x = 19000;
    in = map_gamepad_to_input(st, gp);
    EXPECT_TRUE(in.stick_x > 40);
    EXPECT_TRUE(in.stick_x < 90);

    // Full deflection symmetry including INT16_MIN (-32768)
    st = GamepadState{};
    st.left_stick_x = std::numeric_limits<int16_t>::max();
    st.left_stick_y = std::numeric_limits<int16_t>::min();
    in = map_gamepad_to_input(st, gp);
    EXPECT_EQ(in.stick_x, static_cast<int8_t>(127));
    EXPECT_EQ(in.stick_y, static_cast<int8_t>(-127));

    // Review Focus #4: INT16_MIN (-32768) with invert_y = 1 maps cleanly to +127 (no overflow UB)
    GamepadBinding sdl_gp = gp;
    sdl_gp.invert_y = 1;
    st = GamepadState{};
    st.left_stick_y = std::numeric_limits<int16_t>::min();
    in = map_gamepad_to_input(st, sdl_gp);
    EXPECT_EQ(in.stick_y, static_cast<int8_t>(127));

    // Action buttons + Select=Taunt + DPadUp fallback WITHOUT firing Taunt
    st = GamepadState{};
    st.buttons = gamepad_bit(GamepadButton::DPadUp);
    in = map_gamepad_to_input(st, gp);
    EXPECT_EQ(in.stick_y, static_cast<int8_t>(127));
    EXPECT_TRUE(!in.has_button(InputButton::Taunt));

    // Symmetric shoulder/trigger defaults: L1 + R1 = Grab, L2 + R2 = Shield
    {
        st = GamepadState{};
        st.buttons = gamepad_bit(GamepadButton::LeftShoulder);
        in = map_gamepad_to_input(st, gp);
        EXPECT_TRUE(in.has_button(InputButton::Grab));
        EXPECT_TRUE(!in.has_button(InputButton::Shield));

        st = GamepadState{};
        st.buttons = gamepad_bit(GamepadButton::RightShoulder);
        in = map_gamepad_to_input(st, gp);
        EXPECT_TRUE(in.has_button(InputButton::Grab));
        EXPECT_TRUE(!in.has_button(InputButton::Shield));

        st = GamepadState{};
        st.buttons = gamepad_bit(GamepadButton::LeftTrigger);
        in = map_gamepad_to_input(st, gp);
        EXPECT_TRUE(in.has_button(InputButton::Shield));
        EXPECT_TRUE(!in.has_button(InputButton::Grab));

        st = GamepadState{};
        st.buttons = gamepad_bit(GamepadButton::RightTrigger);
        in = map_gamepad_to_input(st, gp);
        EXPECT_TRUE(in.has_button(InputButton::Shield));
        EXPECT_TRUE(!in.has_button(InputButton::Grab));
    }

    st = GamepadState{};
    st.buttons = static_cast<uint16_t>(
        gamepad_bit(GamepadButton::North) |
        gamepad_bit(GamepadButton::South) |
        gamepad_bit(GamepadButton::East) |
        gamepad_bit(GamepadButton::LeftTrigger) |
        gamepad_bit(GamepadButton::RightShoulder) |
        gamepad_bit(GamepadButton::Select));
    in = map_gamepad_to_input(st, gp);
    EXPECT_TRUE(in.has_button(InputButton::Jump));
    EXPECT_TRUE(in.has_button(InputButton::Attack));
    EXPECT_TRUE(in.has_button(InputButton::Special));
    EXPECT_TRUE(in.has_button(InputButton::Shield));
    EXPECT_TRUE(in.has_button(InputButton::Grab));
    EXPECT_TRUE(in.has_button(InputButton::Taunt));

    // Analog stick outside deadzone overrides D-pad fallback
    st = GamepadState{};
    st.left_stick_x = -32767;
    st.buttons = gamepad_bit(GamepadButton::DPadRight);
    in = map_gamepad_to_input(st, gp);
    EXPECT_EQ(in.stick_x, static_cast<int8_t>(-127));

    // Disabling dpad_as_stick ignores D-pad for stick output
    GamepadBinding no_dpad = gp;
    no_dpad.dpad_as_stick = 0;
    st = GamepadState{};
    st.buttons = gamepad_bit(GamepadButton::DPadLeft);
    in = map_gamepad_to_input(st, no_dpad);
    EXPECT_EQ(in.stick_x, static_cast<int8_t>(0));
}

int main() {
    return edgecase::test::run_all();
}
