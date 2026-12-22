#include "Android/AndroidApp.h"
#include "Core/Log.h"
#include "Core/Memory.h"
#include "NovaJniBridge.h"

#include <android/input.h>

namespace nova {

namespace {
constexpr const char* kTag = "NOVA_APP";
std::atomic<AndroidEngineApp*> gActiveApp{nullptr};
std::mutex gEarlyJniMutex;
struct EarlyJniState {
    bool hasStorage = false;
    std::string internalPath;
    std::string externalPath;
    bool hasMetrics = false;
    f32 refreshHz = 60.0f;
    f32 dpi = 320.0f;
    i32 sdk = 0;
    bool hasThermal = false;
    i32 thermal = 0;
} gEarlyJni;
} // namespace

AndroidEngineApp* AndroidEngineApp::ActiveInstance() noexcept {
    return gActiveApp.load(std::memory_order_acquire);
}

AndroidEngineApp::AndroidEngineApp(android_app* app) : app_(app) {
    app_->userData = this;
    app_->onAppCmd = HandleAppCmd;
    app_->onInputEvent = HandleInputEvent;
    {
        std::lock_guard<std::mutex> lock(gEarlyJniMutex);
        if (gEarlyJni.hasMetrics) {
            deviceInfo_.refreshRateHz = gEarlyJni.refreshHz;
            deviceInfo_.densityDpi = gEarlyJni.dpi;
            deviceInfo_.sdkLevel = gEarlyJni.sdk;
        }
        if (gEarlyJni.hasThermal) {
            deviceInfo_.thermalStatus = static_cast<ThermalStatus>(gEarlyJni.thermal);
        }
        if (gEarlyJni.hasStorage) {
            deviceInfo_.internalStoragePath = gEarlyJni.internalPath;
            deviceInfo_.externalStoragePath = gEarlyJni.externalPath;
            pendingInternalPath_ = gEarlyJni.internalPath;
            hasPendingStorage_.store(true, std::memory_order_relaxed);
        }
    }
    gActiveApp.store(this, std::memory_order_release);

    MemoryTracker::Instance().RegisterLowMemoryCallback([this](i32 trimLevel) {
        renderer_.OnLowMemory(trimLevel);
    });
}

AndroidEngineApp::~AndroidEngineApp() {
    gActiveApp.store(nullptr, std::memory_order_release);
    renderer_.Shutdown();
}

void AndroidEngineApp::HandleAppCmd(android_app* app, int32_t cmd) {
    if (auto* self = static_cast<AndroidEngineApp*>(app->userData)) self->OnCommand(cmd);
}

int32_t AndroidEngineApp::HandleInputEvent(android_app* app, AInputEvent* event) {
    if (auto* self = static_cast<AndroidEngineApp*>(app->userData)) return self->OnInput(event);
    return 0;
}

void AndroidEngineApp::OnCommand(int32_t cmd) {
    switch (cmd) {
        case APP_CMD_INIT_WINDOW:
            if (app_->window != nullptr) {
                {
                    std::lock_guard<std::mutex> lock(deviceMutex_);
                    deviceInfo_.screenWidth = static_cast<u32>(std::max(1, ANativeWindow_getWidth(app_->window)));
                    deviceInfo_.screenHeight = static_cast<u32>(std::max(1, ANativeWindow_getHeight(app_->window)));
                }
                if (!renderer_.HasSurface() && !initFailed_) {
#if defined(NDEBUG)
                    constexpr bool kValidation = false;
#else
                    constexpr bool kValidation = true;
#endif
                    Result r = !renderer_.IsInitialized()
                                   ? renderer_.Initialize(app_->window, app_->activity->assetManager, kValidation)
                                   : renderer_.OnWindowCreated(app_->window);
                    if (!r.ok()) {
                        initFailed_ = true;
                        NOVA_LOGF(kTag, "Vulkan init failed: %s", r.message.c_str());
                    } else {
                        cachedQualityIdx_.store(static_cast<u32>(renderer_.GetQualityPreset()), std::memory_order_relaxed);
                        timer_.Reset();
                    }
                }
            }
            break;

        case APP_CMD_TERM_WINDOW:
            renderer_.OnWindowDestroyed();
            input_.Reset();
            driveLeft_ = driveRight_ = driveGas_ = driveBrake_ = driveBoost_ = driveDrift_ = false;
            break;

        case APP_CMD_WINDOW_RESIZED:
        case APP_CMD_CONFIG_CHANGED:
            if (app_->window != nullptr && renderer_.IsReady()) {
                std::lock_guard<std::mutex> lock(deviceMutex_);
                deviceInfo_.screenWidth = static_cast<u32>(std::max(1, ANativeWindow_getWidth(app_->window)));
                deviceInfo_.screenHeight = static_cast<u32>(std::max(1, ANativeWindow_getHeight(app_->window)));
            }
            break;

        case APP_CMD_GAINED_FOCUS:
            hasFocus_ = true;
            paused_ = false;
            renderer_.SetPaused(false);
            timer_.Reset();
            break;

        case APP_CMD_LOST_FOCUS:
            hasFocus_ = false;
            break;

        case APP_CMD_PAUSE:
            paused_ = true;
            renderer_.SetPaused(true);
            input_.Reset();
            driveLeft_ = driveRight_ = driveGas_ = driveBrake_ = driveBoost_ = driveDrift_ = false;
            break;

        case APP_CMD_RESUME:
            paused_ = false;
            renderer_.SetPaused(false);
            timer_.Reset();
            break;

        case APP_CMD_LOW_MEMORY:
            MemoryTracker::Instance().NotifyLowMemory(80);
            break;

        case APP_CMD_DESTROY:
            renderer_.Shutdown();
            break;

        default:
            break;
    }
}

int32_t AndroidEngineApp::OnInput(AInputEvent* event) {
    const int32_t type = AInputEvent_getType(event);
    const int32_t source = AInputEvent_getSource(event);

    if (type == AINPUT_EVENT_TYPE_MOTION) {
        if ((source & AINPUT_SOURCE_JOYSTICK) == AINPUT_SOURCE_JOYSTICK) {
            input_.OnGamepadAxes(
                AMotionEvent_getAxisValue(event, AMOTION_EVENT_AXIS_X, 0),
                AMotionEvent_getAxisValue(event, AMOTION_EVENT_AXIS_Y, 0),
                AMotionEvent_getAxisValue(event, AMOTION_EVENT_AXIS_Z, 0),
                AMotionEvent_getAxisValue(event, AMOTION_EVENT_AXIS_RZ, 0),
                AMotionEvent_getAxisValue(event, AMOTION_EVENT_AXIS_LTRIGGER, 0),
                AMotionEvent_getAxisValue(event, AMOTION_EVENT_AXIS_RTRIGGER, 0));
            return 1;
        }
        const int32_t fullAction = AMotionEvent_getAction(event);
        const int32_t action = fullAction & AMOTION_EVENT_ACTION_MASK;
        const int32_t pointerIdx = (fullAction & AMOTION_EVENT_ACTION_POINTER_INDEX_MASK) >>
                                   AMOTION_EVENT_ACTION_POINTER_INDEX_SHIFT;
        const u64 timeNs = static_cast<u64>(AMotionEvent_getEventTime(event));
        switch (action) {
            case AMOTION_EVENT_ACTION_DOWN:
            case AMOTION_EVENT_ACTION_POINTER_DOWN:
                input_.OnTouchEvent(PointerAction::Down, AMotionEvent_getPointerId(event, pointerIdx),
                                    AMotionEvent_getX(event, pointerIdx), AMotionEvent_getY(event, pointerIdx), timeNs);
                return 1;
            case AMOTION_EVENT_ACTION_MOVE: {
                const std::size_t count = AMotionEvent_getPointerCount(event);
                for (std::size_t i = 0; i < count; ++i) {
                    input_.OnTouchEvent(PointerAction::Move, AMotionEvent_getPointerId(event, i),
                                        AMotionEvent_getX(event, i), AMotionEvent_getY(event, i), timeNs);
                }
                return 1;
            }
            case AMOTION_EVENT_ACTION_UP:
            case AMOTION_EVENT_ACTION_POINTER_UP:
                input_.OnTouchEvent(PointerAction::Up, AMotionEvent_getPointerId(event, pointerIdx),
                                    AMotionEvent_getX(event, pointerIdx), AMotionEvent_getY(event, pointerIdx), timeNs);
                return 1;
            case AMOTION_EVENT_ACTION_CANCEL:
                input_.OnTouchEvent(PointerAction::Cancel, 0, 0, 0, timeNs);
                return 1;
            default: break;
        }
    } else if (type == AINPUT_EVENT_TYPE_KEY) {
        const int32_t keyAction = AKeyEvent_getAction(event);
        const int32_t keyCode = AKeyEvent_getKeyCode(event);
        const bool down = (keyAction == AKEY_EVENT_ACTION_DOWN);
        if (keyAction == AKEY_EVENT_ACTION_DOWN || keyAction == AKEY_EVENT_ACTION_UP) {
            input_.OnKeyEvent(keyCode, down);
            if (keyCode == AKEYCODE_SHIFT_LEFT || keyCode == AKEYCODE_SHIFT_RIGHT) driveBoost_.store(down, std::memory_order_relaxed);
            if (keyCode == AKEYCODE_SPACE) driveDrift_.store(down, std::memory_order_relaxed);
            if (down && keyCode == AKEYCODE_C) RequestCycleCamera();
            if (down && keyCode == AKEYCODE_V) RequestCycleWeather();
            if (down && keyCode == AKEYCODE_M) RequestToggleMute();
            if (down && keyCode == AKEYCODE_R) RequestRestartGame();
            if (down && keyCode == AKEYCODE_ENTER) RequestStartGame();
            if (keyCode == AKEYCODE_VOLUME_UP || keyCode == AKEYCODE_VOLUME_DOWN || keyCode == AKEYCODE_BACK) return 0;
            return 1;
        }
    }
    return 0;
}

void AndroidEngineApp::ProcessPendingActions() {
    if (hasPendingStorage_.exchange(false, std::memory_order_relaxed)) {
        std::string p;
        {
            std::lock_guard<std::mutex> lock(deviceMutex_);
            p = pendingInternalPath_;
        }
        renderer_.SetStoragePath(p);
    }
    const i32 trim = pendingTrimLevel_.exchange(-1, std::memory_order_relaxed);
    if (trim >= 0) MemoryTracker::Instance().NotifyLowMemory(trim);

    if (reqStartGame_.exchange(false, std::memory_order_relaxed)) renderer_.StartGame();
    if (reqRestartGame_.exchange(false, std::memory_order_relaxed)) renderer_.RestartRun();
    if (reqCycleQuality_.exchange(false, std::memory_order_relaxed)) renderer_.CycleQualityPreset();
    if (reqCycleCamera_.exchange(false, std::memory_order_relaxed)) renderer_.CycleCameraMode();
    if (reqCycleWeather_.exchange(false, std::memory_order_relaxed)) renderer_.CycleWeather();
    if (reqToggleMute_.exchange(false, std::memory_order_relaxed)) renderer_.ToggleMute();
    if (reqToggleDebugHud_.exchange(false, std::memory_order_relaxed)) renderer_.ToggleDebugHud();

    cachedQualityIdx_.store(static_cast<u32>(renderer_.GetQualityPreset()), std::memory_order_relaxed);
    cachedCameraIdx_.store(static_cast<u32>(renderer_.Game().ActiveCameraMode()), std::memory_order_relaxed);
    cachedWeatherIdx_.store(static_cast<u32>(renderer_.Game().Weather().Mode()), std::memory_order_relaxed);
    cachedMuted_.store(renderer_.Game().IsMuted(), std::memory_order_relaxed);
    cachedPhase_.store(static_cast<i32>(renderer_.Game().Phase()), std::memory_order_relaxed);
}

void AndroidEngineApp::Run() {
    NOVA_LOGI(kTag, "SOLARIS DRIFT (NOVA ENGINE v%s) main loop started", kEngineVersionString);
    while (true) {
        int events = 0;
        android_poll_source* source = nullptr;
        const int timeoutMs = (renderer_.IsReady() && hasFocus_ && !paused_) ? 0 : 100;
        while (ALooper_pollOnce(timeoutMs, nullptr, &events, reinterpret_cast<void**>(&source)) >= 0) {
            if (source) source->process(app_, source);
            if (app_->destroyRequested != 0) {
                renderer_.Shutdown();
                return;
            }
        }
        ProcessPendingActions();
        if (renderer_.IsReady() && hasFocus_ && !paused_) {
            const f32 dt = timer_.Tick(0.05f);
            DeviceInfo snapshot;
            {
                std::lock_guard<std::mutex> lock(deviceMutex_);
                snapshot = deviceInfo_;
            }
            const TouchDriveControls touch{
                driveLeft_.load(std::memory_order_relaxed),
                driveRight_.load(std::memory_order_relaxed),
                driveGas_.load(std::memory_order_relaxed),
                driveBrake_.load(std::memory_order_relaxed),
                driveBoost_.load(std::memory_order_relaxed),
                driveDrift_.load(std::memory_order_relaxed),
            };
            renderer_.RenderFrame(input_, touch, snapshot, dt);
        }
    }
}

void AndroidEngineApp::PostTrimMemory(i32 trimLevel) { pendingTrimLevel_.store(trimLevel, std::memory_order_relaxed); }
void AndroidEngineApp::SetThermalStatus(i32 status) {
    std::lock_guard<std::mutex> lock(deviceMutex_);
    deviceInfo_.thermalStatus = static_cast<ThermalStatus>(status);
}
void AndroidEngineApp::SetDeviceMetrics(f32 refreshRateHz, f32 densityDpi, i32 sdkLevel) {
    std::lock_guard<std::mutex> lock(deviceMutex_);
    deviceInfo_.refreshRateHz = refreshRateHz;
    deviceInfo_.densityDpi = densityDpi;
    deviceInfo_.sdkLevel = sdkLevel;
}
void AndroidEngineApp::SetStoragePaths(std::string internalPath, std::string externalPath) {
    std::lock_guard<std::mutex> lock(deviceMutex_);
    deviceInfo_.internalStoragePath = internalPath;
    deviceInfo_.externalStoragePath = std::move(externalPath);
    pendingInternalPath_ = std::move(internalPath);
    hasPendingStorage_.store(true, std::memory_order_relaxed);
}

void AndroidEngineApp::RequestStartGame() { reqStartGame_.store(true, std::memory_order_relaxed); }
void AndroidEngineApp::RequestRestartGame() { reqRestartGame_.store(true, std::memory_order_relaxed); }
void AndroidEngineApp::SetDriveControl(i32 controlId, bool pressed) {
    switch (controlId) {
        case 0: driveLeft_.store(pressed, std::memory_order_relaxed); break;
        case 1: driveRight_.store(pressed, std::memory_order_relaxed); break;
        case 2: driveGas_.store(pressed, std::memory_order_relaxed); break;
        case 3: driveBrake_.store(pressed, std::memory_order_relaxed); break;
        case 4: driveBoost_.store(pressed, std::memory_order_relaxed); break;
        case 5: driveDrift_.store(pressed, std::memory_order_relaxed); break;
        default: break;
    }
}
void AndroidEngineApp::RequestCycleQuality() { reqCycleQuality_.store(true, std::memory_order_relaxed); }
void AndroidEngineApp::RequestCycleCamera() { reqCycleCamera_.store(true, std::memory_order_relaxed); }
void AndroidEngineApp::RequestCycleWeather() { reqCycleWeather_.store(true, std::memory_order_relaxed); }
void AndroidEngineApp::RequestToggleMute() { reqToggleMute_.store(true, std::memory_order_relaxed); }
void AndroidEngineApp::RequestToggleDebugHud() { reqToggleDebugHud_.store(true, std::memory_order_relaxed); }

const char* AndroidEngineApp::CurrentQualityLabel() const noexcept {
    return QualityPresetName(static_cast<QualityPreset>(cachedQualityIdx_.load(std::memory_order_relaxed)));
}
const char* AndroidEngineApp::CurrentCameraLabel() const noexcept {
    return CameraModeName(static_cast<CameraMode>(cachedCameraIdx_.load(std::memory_order_relaxed)));
}
const char* AndroidEngineApp::CurrentWeatherLabel() const noexcept {
    return WeatherModeName(static_cast<WeatherMode>(cachedWeatherIdx_.load(std::memory_order_relaxed)));
}
bool AndroidEngineApp::IsMuted() const noexcept { return cachedMuted_.load(std::memory_order_relaxed); }
i32 AndroidEngineApp::CurrentGamePhase() const noexcept { return cachedPhase_.load(std::memory_order_relaxed); }

} // namespace nova

extern "C" {

static std::string JStringToStd(JNIEnv* env, jstring s) {
    if (!env || !s) return {};
    const char* chars = env->GetStringUTFChars(s, nullptr);
    if (!chars) return {};
    std::string out(chars);
    env->ReleaseStringUTFChars(s, chars);
    return out;
}

JNIEXPORT void JNICALL Java_com_novaengine_app_NovaActivity_nativeOnTrimMemory(JNIEnv*, jobject, jint trimLevel) {
    if (auto* app = nova::AndroidEngineApp::ActiveInstance()) app->PostTrimMemory(trimLevel);
}
JNIEXPORT void JNICALL Java_com_novaengine_app_NovaActivity_nativeOnThermalStatus(JNIEnv*, jobject, jint status) {
    if (auto* app = nova::AndroidEngineApp::ActiveInstance()) {
        app->SetThermalStatus(status);
    } else {
        std::lock_guard<std::mutex> lock(nova::gEarlyJniMutex);
        nova::gEarlyJni.hasThermal = true;
        nova::gEarlyJni.thermal = status;
    }
}
JNIEXPORT void JNICALL Java_com_novaengine_app_NovaActivity_nativeSetDeviceMetrics(
    JNIEnv*, jobject, jfloat refreshRateHz, jfloat densityDpi, jint sdkLevel) {
    if (auto* app = nova::AndroidEngineApp::ActiveInstance()) {
        app->SetDeviceMetrics(refreshRateHz, densityDpi, sdkLevel);
    } else {
        std::lock_guard<std::mutex> lock(nova::gEarlyJniMutex);
        nova::gEarlyJni.hasMetrics = true;
        nova::gEarlyJni.refreshHz = refreshRateHz;
        nova::gEarlyJni.dpi = densityDpi;
        nova::gEarlyJni.sdk = sdkLevel;
    }
}
JNIEXPORT void JNICALL Java_com_novaengine_app_NovaActivity_nativeSetStoragePaths(
    JNIEnv* env, jobject, jstring internalPath, jstring externalPath) {
    auto iPath = JStringToStd(env, internalPath);
    auto ePath = JStringToStd(env, externalPath);
    if (auto* app = nova::AndroidEngineApp::ActiveInstance()) {
        app->SetStoragePaths(std::move(iPath), std::move(ePath));
    } else {
        std::lock_guard<std::mutex> lock(nova::gEarlyJniMutex);
        nova::gEarlyJni.hasStorage = true;
        nova::gEarlyJni.internalPath = std::move(iPath);
        nova::gEarlyJni.externalPath = std::move(ePath);
    }
}
JNIEXPORT void JNICALL Java_com_novaengine_app_NovaActivity_nativeStartGame(JNIEnv*, jobject) {
    if (auto* app = nova::AndroidEngineApp::ActiveInstance()) app->RequestStartGame();
}
JNIEXPORT void JNICALL Java_com_novaengine_app_NovaActivity_nativeRestartGame(JNIEnv*, jobject) {
    if (auto* app = nova::AndroidEngineApp::ActiveInstance()) app->RequestRestartGame();
}
JNIEXPORT void JNICALL Java_com_novaengine_app_NovaActivity_nativeSetDriveControl(JNIEnv*, jobject, jint id, jboolean pressed) {
    if (auto* app = nova::AndroidEngineApp::ActiveInstance()) app->SetDriveControl(id, pressed == JNI_TRUE);
}
JNIEXPORT void JNICALL Java_com_novaengine_app_NovaActivity_nativeCycleQualityPreset(JNIEnv*, jobject) {
    if (auto* app = nova::AndroidEngineApp::ActiveInstance()) app->RequestCycleQuality();
}
JNIEXPORT void JNICALL Java_com_novaengine_app_NovaActivity_nativeCycleCameraMode(JNIEnv*, jobject) {
    if (auto* app = nova::AndroidEngineApp::ActiveInstance()) app->RequestCycleCamera();
}
JNIEXPORT void JNICALL Java_com_novaengine_app_NovaActivity_nativeCycleWeather(JNIEnv*, jobject) {
    if (auto* app = nova::AndroidEngineApp::ActiveInstance()) app->RequestCycleWeather();
}
JNIEXPORT void JNICALL Java_com_novaengine_app_NovaActivity_nativeToggleMute(JNIEnv*, jobject) {
    if (auto* app = nova::AndroidEngineApp::ActiveInstance()) app->RequestToggleMute();
}
JNIEXPORT void JNICALL Java_com_novaengine_app_NovaActivity_nativeToggleDebugHud(JNIEnv*, jobject) {
    if (auto* app = nova::AndroidEngineApp::ActiveInstance()) app->RequestToggleDebugHud();
}
JNIEXPORT jstring JNICALL Java_com_novaengine_app_NovaActivity_nativeGetQualityLabel(JNIEnv* env, jobject) {
    const char* l = "MED";
    if (auto* app = nova::AndroidEngineApp::ActiveInstance()) l = app->CurrentQualityLabel();
    return env->NewStringUTF(l);
}
JNIEXPORT jstring JNICALL Java_com_novaengine_app_NovaActivity_nativeGetCameraLabel(JNIEnv* env, jobject) {
    const char* l = "CHASE";
    if (auto* app = nova::AndroidEngineApp::ActiveInstance()) l = app->CurrentCameraLabel();
    return env->NewStringUTF(l);
}
JNIEXPORT jstring JNICALL Java_com_novaengine_app_NovaActivity_nativeGetWeatherLabel(JNIEnv* env, jobject) {
    const char* l = "SUN";
    if (auto* app = nova::AndroidEngineApp::ActiveInstance()) l = app->CurrentWeatherLabel();
    return env->NewStringUTF(l);
}
JNIEXPORT jboolean JNICALL Java_com_novaengine_app_NovaActivity_nativeIsMuted(JNIEnv*, jobject) {
    return (nova::AndroidEngineApp::ActiveInstance() && nova::AndroidEngineApp::ActiveInstance()->IsMuted()) ? JNI_TRUE : JNI_FALSE;
}
JNIEXPORT jint JNICALL Java_com_novaengine_app_NovaActivity_nativeGetGamePhase(JNIEnv*, jobject) {
    return nova::AndroidEngineApp::ActiveInstance() ? static_cast<jint>(nova::AndroidEngineApp::ActiveInstance()->CurrentGamePhase()) : 0;
}

} // extern "C"
