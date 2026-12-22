#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd "${SCRIPT_DIR}/.." && pwd)"
SHADER_DIR="${ROOT_DIR}/Shaders"
OUT_DIR="${ROOT_DIR}/AndroidApp/assets/shaders"

ANDROID_SDK="${ANDROID_HOME:-/opt/android-sdk}"
NDK_DIR="${ANDROID_NDK_HOME:-${ANDROID_SDK}/ndk/27.3.13750724}"
GLSLC="${NDK_DIR}/shader-tools/linux-x86_64/glslc"
SPIRV_VAL="${NDK_DIR}/shader-tools/linux-x86_64/spirv-val"

if [[ ! -x "${GLSLC}" ]]; then
    GLSLC="$(command -v glslc || true)"
fi
if [[ -z "${GLSLC}" ]]; then
    echo "ERROR: glslc not found. Check ANDROID_NDK_HOME (${NDK_DIR})." >&2
    exit 1
fi

mkdir -p "${OUT_DIR}"
for shader in sky.vert sky.frag shadow.vert pbr_basic.vert pbr_basic.frag terrain.frag water.vert water.frag hud.vert hud.frag; do
    echo "[SHADER] ${shader} -> ${shader}.spv"
    "${GLSLC}" --target-env=vulkan1.1 -O "${SHADER_DIR}/${shader}" -o "${OUT_DIR}/${shader}.spv"
    if [[ -x "${SPIRV_VAL}" ]]; then
        "${SPIRV_VAL}" --target-env vulkan1.1 "${OUT_DIR}/${shader}.spv"
    fi
done
echo "All shaders compiled and validated successfully."
