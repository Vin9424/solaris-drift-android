#pragma once

#include "Core/Math.h"
#include "Core/Types.h"
#include <array>

namespace nova {

enum class PointerAction : u8 {
    Down = 0,
    Move,
    Up,
    Cancel,
};

struct TouchPointer {
    i32 id = -1;
    Vec2 pos{};
    Vec2 prevPos{};
    bool active = false;
};

struct InputState {
    // Per-frame gesture outputs (cleared by BeginFrame / ConsumeDeltas)
    Vec2 orbitDeltaPx{};
    Vec2 panDeltaPx{};
    f32 pinchDeltaPx = 0.0f;
    bool doubleTapTriggered = false;

    // Continuous keyboard / gamepad state
    Vec2 moveAxes{};     // x = strafe, y = forward
    Vec2 lookAxes{};     // x = yaw, y = pitch
    f32 zoomAxis = 0.0f; // -1 zoom in, +1 zoom out

    u32 activeTouchCount = 0;
};

class InputManager {
public:
    static constexpr std::size_t kMaxPointers = 10;

    void OnTouchEvent(PointerAction action, i32 pointerId, f32 x, f32 y, u64 timestampNs = 0);
    void OnKeyEvent(i32 keyCode, bool pressed);
    void OnGamepadAxes(f32 leftX, f32 leftY, f32 rightX, f32 rightY, f32 leftTrigger, f32 rightTrigger);

    void UpdateKeyboardAxes() noexcept;
    [[nodiscard]] InputState ConsumeFrameState() noexcept;
    [[nodiscard]] u32 ActiveTouchCount() const noexcept;
    void Reset() noexcept;

private:
    TouchPointer* FindPointer(i32 id) noexcept;
    TouchPointer* FindFreeSlot() noexcept;
    void ClearAllPointers() noexcept;

    std::array<TouchPointer, kMaxPointers> pointers_{};
    InputState frame_{};
    f32 lastPinchDist_ = -1.0f;
    u64 lastTapTimeNs_ = 0;
    Vec2 lastTapPos_{};

    // Simple key flags (Android AKEYCODE values match standard constants)
    bool keyW_ = false;
    bool keyS_ = false;
    bool keyA_ = false;
    bool keyD_ = false;
    bool keyQ_ = false;
    bool keyE_ = false;
    bool keyLeft_ = false;
    bool keyRight_ = false;
    bool keyUp_ = false;
    bool keyDown_ = false;

    Vec2 padMove_{};
    Vec2 padLook_{};
    f32 padZoom_ = 0.0f;
};

} // namespace nova
