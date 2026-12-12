#pragma once

#include "touchpad_regions.h"
#include "virtual_gamepad.h"
#include "xinput_reader.h"

#include <chrono>
#include <charconv>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace controller_native {

struct SequenceButton {
    std::string_view name;
    bool GamepadOutputState::*digital;
    float GamepadOutputState::*trigger = nullptr;
};

inline constexpr SequenceButton sequence_buttons[] = {
    {"A", &GamepadOutputState::a}, {"B", &GamepadOutputState::b},
    {"X", &GamepadOutputState::x}, {"Y", &GamepadOutputState::y},
    {"LB", &GamepadOutputState::lb}, {"RB", &GamepadOutputState::rb},
    {"LT", nullptr, &GamepadOutputState::left_trigger}, {"RT", nullptr, &GamepadOutputState::right_trigger},
    {"L3", &GamepadOutputState::left_thumb}, {"R3", &GamepadOutputState::right_thumb},
    {"UP", &GamepadOutputState::dpad_up}, {"DOWN", &GamepadOutputState::dpad_down},
    {"LEFT", &GamepadOutputState::dpad_left}, {"RIGHT", &GamepadOutputState::dpad_right},
    {"BACK", &GamepadOutputState::back}, {"START", &GamepadOutputState::start},
};

struct SequenceStep {
    const SequenceButton* button;
    int delay_ms = -1; // Unspecified in legacy profiles; use the profile's gap.
    bool operator==(const SequenceStep& other) const noexcept {
        return button == other.button && delay_ms == other.delay_ms;
    }
};
using ButtonSequence = std::vector<SequenceStep>;

inline ButtonSequence parse_button_sequence(std::string_view text) {
    ButtonSequence steps;
    if (text.empty()) return steps;
    for (;;) {
        const auto end = text.find(',');
        const auto token = text.substr(0, end);
        const auto separator = token.find('@');
        const auto name = token.substr(0, separator);
        const SequenceButton* selected = nullptr;
        for (const auto& button : sequence_buttons)
            if (button.name == name) selected = &button;
        if (!selected) throw std::runtime_error("unknown sequence button");
        int delay = -1;
        if (separator != token.npos) {
            const auto raw = token.substr(separator + 1);
            const auto parsed = std::from_chars(raw.data(), raw.data() + raw.size(), delay);
            if (raw.empty() || raw.front() == '-' || parsed.ec != std::errc{} ||
                parsed.ptr != raw.data() + raw.size() || delay > 5000)
                throw std::runtime_error("expected step delay from 0 to 5000 ms");
        }
        steps.push_back({selected, delay});
        if (end == text.npos) return steps;
        text.remove_prefix(end + 1);
    }
}

struct TouchSequenceConfig {
    ButtonSequence upper, lower;
    int gap_ms = 50;
    bool upper_repeat = false, lower_repeat = false;
    bool configured() const noexcept { return !upper.empty() || !lower.empty(); }
};

inline unsigned touch_sequence_regions(const PhysicalGamepadState& physical) noexcept {
    unsigned regions = 0;
    if (physical.connected) {
        for (const auto& finger : physical.touchpad_fingers) {
            if (finger.active && finger.x >= .75f && finger.x <= 1 && finger.y >= 0 && finger.y <= 1)
                regions |= finger.y <= kTouchpadMacroSplitY ? 1u : 2u;
        }
    }
    return regions;
}

class TouchSequencePlayer {
public:
    using Clock = std::chrono::steady_clock;

    void reset(bool inside) noexcept {
        *this = {};
        inside_ = inside;
    }

    void apply(const ButtonSequence& steps, bool inside, int gap_ms,
               Clock::time_point now, GamepadOutputState& output, bool repeat = false) noexcept {
        if (steps.empty()) return;
        const bool entered = inside && !inside_;
        inside_ = inside;
        if (repeat && !inside) {
            active_ = pressed_ = false;
            return;
        }
        if (!active_ && entered) {
            index_ = 0;
            active_ = true;
            press(now);
        } else if (active_ && now >= deadline_) {
            if (pressed_) {
                int delay = steps[index_].delay_ms;
                if (delay < 0) delay = gap_ms;
                if (++index_ == steps.size()) {
                    active_ = repeat;
                    index_ = 0;
                }
                pressed_ = false;
                deadline_ = now + std::chrono::milliseconds(delay);
            } else {
                press(now);
            }
        }
        if (active_ && pressed_) {
            const auto& key = *steps[index_].button;
            if (key.digital) output.*key.digital = true;
            else output.*key.trigger = 1.f;
        }
    }

private:
    void press(Clock::time_point now) noexcept {
        pressed_ = true;
        deadline_ = now + std::chrono::milliseconds(20);
    }
    bool inside_ = false, active_ = false, pressed_ = false;
    std::size_t index_ = 0;
    Clock::time_point deadline_{};
};

} // namespace controller_native
