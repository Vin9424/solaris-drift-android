#pragma once

#include <jni.h>

extern "C" {

JNIEXPORT void JNICALL Java_com_novaengine_app_NovaActivity_nativeOnTrimMemory(
    JNIEnv* env, jobject thiz, jint trimLevel);

JNIEXPORT void JNICALL Java_com_novaengine_app_NovaActivity_nativeOnThermalStatus(
    JNIEnv* env, jobject thiz, jint status);

JNIEXPORT void JNICALL Java_com_novaengine_app_NovaActivity_nativeSetDeviceMetrics(
    JNIEnv* env, jobject thiz, jfloat refreshRateHz, jfloat densityDpi, jint sdkLevel);

JNIEXPORT void JNICALL Java_com_novaengine_app_NovaActivity_nativeSetStoragePaths(
    JNIEnv* env, jobject thiz, jstring internalPath, jstring externalPath);

JNIEXPORT void JNICALL Java_com_novaengine_app_NovaActivity_nativeStartGame(
    JNIEnv* env, jobject thiz);

JNIEXPORT void JNICALL Java_com_novaengine_app_NovaActivity_nativeRestartGame(
    JNIEnv* env, jobject thiz);

JNIEXPORT void JNICALL Java_com_novaengine_app_NovaActivity_nativeSetDriveControl(
    JNIEnv* env, jobject thiz, jint controlId, jboolean pressed);

JNIEXPORT void JNICALL Java_com_novaengine_app_NovaActivity_nativeCycleQualityPreset(
    JNIEnv* env, jobject thiz);

JNIEXPORT void JNICALL Java_com_novaengine_app_NovaActivity_nativeCycleCameraMode(
    JNIEnv* env, jobject thiz);

JNIEXPORT void JNICALL Java_com_novaengine_app_NovaActivity_nativeCycleWeather(
    JNIEnv* env, jobject thiz);

JNIEXPORT void JNICALL Java_com_novaengine_app_NovaActivity_nativeToggleMute(
    JNIEnv* env, jobject thiz);

JNIEXPORT void JNICALL Java_com_novaengine_app_NovaActivity_nativeToggleDebugHud(
    JNIEnv* env, jobject thiz);

JNIEXPORT jstring JNICALL Java_com_novaengine_app_NovaActivity_nativeGetQualityLabel(
    JNIEnv* env, jobject thiz);

JNIEXPORT jstring JNICALL Java_com_novaengine_app_NovaActivity_nativeGetCameraLabel(
    JNIEnv* env, jobject thiz);

JNIEXPORT jstring JNICALL Java_com_novaengine_app_NovaActivity_nativeGetWeatherLabel(
    JNIEnv* env, jobject thiz);

JNIEXPORT jboolean JNICALL Java_com_novaengine_app_NovaActivity_nativeIsMuted(
    JNIEnv* env, jobject thiz);

JNIEXPORT jint JNICALL Java_com_novaengine_app_NovaActivity_nativeGetGamePhase(
    JNIEnv* env, jobject thiz);

} // extern "C"
