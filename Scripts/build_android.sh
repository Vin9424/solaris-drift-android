#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd "${SCRIPT_DIR}/.." && pwd)"

export ANDROID_HOME="${ANDROID_HOME:-/opt/android-sdk}"
export ANDROID_SDK_ROOT="${ANDROID_HOME}"

echo "=== [1/4] Compiling and validating SPIR-V shaders ==="
bash "${SCRIPT_DIR}/compile_shaders.sh"

echo "=== [2/4] Building and running host C++20 unit tests ==="
cmake -S "${ROOT_DIR}" -B "${ROOT_DIR}/build-host" -G Ninja -DNOVA_BUILD_TESTS=ON -DCMAKE_BUILD_TYPE=Release
cmake --build "${ROOT_DIR}/build-host"
ctest --test-dir "${ROOT_DIR}/build-host" --output-on-failure

echo "=== [3/4] Building Android Debug APK and AAB (arm64-v8a) ==="
gradle --project-dir "${ROOT_DIR}" :AndroidApp:app:assembleDebug :AndroidApp:app:bundleDebug --no-daemon

APK_PATH="${ROOT_DIR}/AndroidApp/app/build/outputs/apk/debug/app-debug.apk"
AAB_PATH="${ROOT_DIR}/AndroidApp/app/build/outputs/bundle/debug/app-debug.aab"

echo "=== [4/4] Verifying outputs ==="
ls -lh "${APK_PATH}" "${AAB_PATH}"
echo "Done."
