#pragma once

#include "Core/Timer.h"
#include "Platform/DeviceInfo.h"
#include "Platform/Input.h"
#include "Renderer/Renderer.h"

#include <android_native_app_glue.h>
#include <atomic>
#include <mutex>

namespace nova {

class AndroidEngineApp {
public:
    explicit AndroidEngineApp(android_app* app);
    ~AndroidEngineApp();

    void Run();

    // Thread-safe JNI entry points
    void PostTrimMemory(i32 trimLevel);
    void SetThermalStatus(i32 status);
    void SetDeviceMetrics(f32 refreshRateHz, f32 densityDpi, i32 sdkLevel);
    void SetStoragePaths(std::string internalPath, std::string externalPath);

    void RequestStartGame();
    void RequestRestartGame();
    void SetDriveControl(i32 controlId, bool pressed);
    void RequestCycleQuality();
    void RequestCycleCamera();
    void RequestCycleWeather();
    void RequestToggleMute();
    void RequestToggleDebugHud();

    [[nodiscard]] const char* CurrentQualityLabel() const noexcept;
    [[nodiscard]] const char* CurrentCameraLabel() const noexcept;
    [[nodiscard]] const char* CurrentWeatherLabel() const noexcept;
    [[nodiscard]] bool IsMuted() const noexcept;
    [[nodiscard]] i32 CurrentGamePhase() const noexcept;

    static AndroidEngineApp* ActiveInstance() noexcept;

private:
    static void HandleAppCmd(android_app* app, int32_t cmd);
    static int32_t HandleInputEvent(android_app* app, AInputEvent* event);

    void ProcessPendingActions();
    void OnCommand(int32_t cmd);
    int32_t OnInput(AInputEvent* event);

    android_app* app_ = nullptr;
    Renderer renderer_;
    InputManager input_;
    Timer timer_;
    mutable std::mutex deviceMutex_;
    DeviceInfo deviceInfo_{};
    std::string pendingInternalPath_;

    bool hasFocus_ = false;
    bool paused_ = false;
    bool initFailed_ = false;

    std::atomic<bool> reqStartGame_{false};
    std::atomic<bool> reqRestartGame_{false};
    std::atomic<bool> reqCycleQuality_{false};
    std::atomic<bool> reqCycleCamera_{false};
    std::atomic<bool> reqCycleWeather_{false};
    std::atomic<bool> reqToggleMute_{false};
    std::atomic<bool> reqToggleDebugHud_{false};
    std::atomic<bool> hasPendingStorage_{false};
    std::atomic<i32> pendingTrimLevel_{-1};

    std::atomic<bool> driveLeft_{false};
    std::atomic<bool> driveRight_{false};
    std::atomic<bool> driveGas_{false};
    std::atomic<bool> driveBrake_{false};
    std::atomic<bool> driveBoost_{false};
    std::atomic<bool> driveDrift_{false};

    std::atomic<u32> cachedQualityIdx_{1};
    std::atomic<u32> cachedCameraIdx_{0};
    std::atomic<u32> cachedWeatherIdx_{0};
    std::atomic<bool> cachedMuted_{false};
    std::atomic<i32> cachedPhase_{0};
};

} // namespace nova
