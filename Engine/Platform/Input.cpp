#include "Platform/Input.h"
#include <cmath>

namespace nova {

namespace {
// Android keycode constants (kept numeric here so host Linux builds do not depend on android/keycodes.h)
constexpr i32 kKeyW = 51;
constexpr i32 kKeyS = 47;
constexpr i32 kKeyA = 29;
constexpr i32 kKeyD = 32;
constexpr i32 kKeyQ = 45;
constexpr i32 kKeyE = 33;
constexpr i32 kKeyDpadUp = 19;
constexpr i32 kKeyDpadDown = 20;
constexpr i32 kKeyDpadLeft = 21;
constexpr i32 kKeyDpadRight = 22;
constexpr u64 kDoubleTapWindowNs = 320'000'000ull; // 320ms
} // namespace

TouchPointer* InputManager::FindPointer(i32 id) noexcept {
    for (auto& p : pointers_) {
        if (p.active && p.id == id) return &p;
    }
    return nullptr;
}

TouchPointer* InputManager::FindFreeSlot() noexcept {
    for (auto& p : pointers_) {
        if (!p.active) return &p;
    }
    return nullptr;
}

u32 InputManager::ActiveTouchCount() const noexcept {
    u32 count = 0;
    for (const auto& p : pointers_) {
        if (p.active) ++count;
    }
    return count;
}

void InputManager::ClearAllPointers() noexcept {
    for (auto& p : pointers_) {
        p = {};
    }
    lastPinchDist_ = -1.0f;
}

void InputManager::OnTouchEvent(PointerAction action, i32 pointerId, f32 x, f32 y, u64 timestampNs) {
    if (action == PointerAction::Cancel) {
        ClearAllPointers();
        return;
    }

    if (action == PointerAction::Down) {
        TouchPointer* slot = FindPointer(pointerId);
        if (!slot) slot = FindFreeSlot();
        if (slot) {
            slot->id = pointerId;
            slot->pos = {x, y};
            slot->prevPos = {x, y};
            slot->active = true;
        }
        const u32 count = ActiveTouchCount();
        if (count == 1 && timestampNs > 0) {
            const f32 dist = (Vec2(x, y) - lastTapPos_).Length();
            if (timestampNs > lastTapTimeNs_ &&
                (timestampNs - lastTapTimeNs_) <= kDoubleTapWindowNs &&
                dist < 80.0f) {
                frame_.doubleTapTriggered = true;
                lastTapTimeNs_ = 0;
            } else {
                lastTapTimeNs_ = timestampNs;
                lastTapPos_ = {x, y};
            }
        }
        lastPinchDist_ = -1.0f;
        return;
    }

    if (action == PointerAction::Up) {
        if (TouchPointer* p = FindPointer(pointerId)) {
            p->active = false;
            p->id = -1;
        }
        lastPinchDist_ = -1.0f;
        return;
    }

    // Move
    if (TouchPointer* p = FindPointer(pointerId)) {
        p->prevPos = p->pos;
        p->pos = {x, y};
    }

    // Evaluate active pointers for orbit (1 finger) or pinch+pan (2 fingers)
    TouchPointer* active[2] = {nullptr, nullptr};
    int found = 0;
    for (auto& p : pointers_) {
        if (p.active) {
            if (found < 2) active[found] = &p;
            ++found;
        }
    }

    if (found == 1 && active[0] && active[0]->id == pointerId) {
        frame_.orbitDeltaPx += (active[0]->pos - active[0]->prevPos);
        lastPinchDist_ = -1.0f;
    } else if (found >= 2 && active[0] && active[1]) {
        const Vec2 diff = active[1]->pos - active[0]->pos;
        const f32 dist = diff.Length();
        if (lastPinchDist_ >= 0.0f) {
            frame_.pinchDeltaPx += (dist - lastPinchDist_);
        }
        lastPinchDist_ = dist;

        if (active[0]->id == pointerId) {
            frame_.panDeltaPx += (active[0]->pos - active[0]->prevPos) * 0.5f;
        } else if (active[1]->id == pointerId) {
            frame_.panDeltaPx += (active[1]->pos - active[1]->prevPos) * 0.5f;
        }
    }
}

void InputManager::OnKeyEvent(i32 keyCode, bool pressed) {
    switch (keyCode) {
        case kKeyW: keyW_ = pressed; break;
        case kKeyS: keyS_ = pressed; break;
        case kKeyA: keyA_ = pressed; break;
        case kKeyD: keyD_ = pressed; break;
        case kKeyQ: keyQ_ = pressed; break;
        case kKeyE: keyE_ = pressed; break;
        case kKeyDpadUp: keyUp_ = pressed; break;
        case kKeyDpadDown: keyDown_ = pressed; break;
        case kKeyDpadLeft: keyLeft_ = pressed; break;
        case kKeyDpadRight: keyRight_ = pressed; break;
        default: break;
    }
}

void InputManager::OnGamepadAxes(f32 leftX, f32 leftY, f32 rightX, f32 rightY, f32 leftTrigger, f32 rightTrigger) {
    auto deadzone = [](f32 v) { return std::fabs(v) < 0.12f ? 0.0f : v; };
    padMove_ = {deadzone(leftX), -deadzone(leftY)};
    padLook_ = {deadzone(rightX), deadzone(rightY)};
    padZoom_ = deadzone(leftTrigger) - deadzone(rightTrigger);
}

void InputManager::UpdateKeyboardAxes() noexcept {
    f32 mx = (keyD_ ? 1.0f : 0.0f) - (keyA_ ? 1.0f : 0.0f) + padMove_.x;
    f32 my = (keyW_ ? 1.0f : 0.0f) - (keyS_ ? 1.0f : 0.0f) + padMove_.y;
    f32 lx = (keyRight_ ? 1.0f : 0.0f) - (keyLeft_ ? 1.0f : 0.0f) + padLook_.x;
    f32 ly = (keyDown_ ? 1.0f : 0.0f) - (keyUp_ ? 1.0f : 0.0f) + padLook_.y;
    f32 z = (keyQ_ ? 1.0f : 0.0f) - (keyE_ ? 1.0f : 0.0f) + padZoom_;

    frame_.moveAxes = {Clamp(mx, -1.0f, 1.0f), Clamp(my, -1.0f, 1.0f)};
    frame_.lookAxes = {Clamp(lx, -1.0f, 1.0f), Clamp(ly, -1.0f, 1.0f)};
    frame_.zoomAxis = Clamp(z, -1.0f, 1.0f);
}

InputState InputManager::ConsumeFrameState() noexcept {
    UpdateKeyboardAxes();
    frame_.activeTouchCount = ActiveTouchCount();
    InputState out = frame_;
    frame_.orbitDeltaPx = {};
    frame_.panDeltaPx = {};
    frame_.pinchDeltaPx = 0.0f;
    frame_.doubleTapTriggered = false;
    // Sync prevPos on held pointers so stagnant touches don't repeat deltas
    for (auto& p : pointers_) {
        if (p.active) p.prevPos = p.pos;
    }
    return out;
}

void InputManager::Reset() noexcept {
    ClearAllPointers();
    frame_ = {};
    keyW_ = keyS_ = keyA_ = keyD_ = keyQ_ = keyE_ = false;
    keyLeft_ = keyRight_ = keyUp_ = keyDown_ = false;
    padMove_ = {};
    padLook_ = {};
    padZoom_ = 0.0f;
}

} // namespace nova
