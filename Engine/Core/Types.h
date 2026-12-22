#pragma once

#include <cstdint>
#include <cstddef>
#include <string>
#include <string_view>

namespace nova {

using i8  = std::int8_t;
using i16 = std::int16_t;
using i32 = std::int32_t;
using i64 = std::int64_t;
using u8  = std::uint8_t;
using u16 = std::uint16_t;
using u32 = std::uint32_t;
using u64 = std::uint64_t;
using f32 = float;
using f64 = double;

inline constexpr u32 kEngineVersionMajor = 0;
inline constexpr u32 kEngineVersionMinor = 1;
inline constexpr u32 kEngineVersionPatch = 0;
inline constexpr const char* kEngineVersionString = "0.1.0";

#if defined(__ANDROID__)
inline constexpr bool kIsAndroid = true;
#else
inline constexpr bool kIsAndroid = false;
#endif

#if defined(__aarch64__)
inline constexpr const char* kTargetArch = "arm64-v8a";
#elif defined(__x86_64__)
inline constexpr const char* kTargetArch = "x86_64";
#elif defined(__arm__)
inline constexpr const char* kTargetArch = "armeabi-v7a";
#else
inline constexpr const char* kTargetArch = "unknown";
#endif

enum class ResultCode : i32 {
    Ok = 0,
    InvalidArg = -1,
    NotSupported = -2,
    OutOfMemory = -3,
    IoError = -4,
    VulkanError = -5,
    SurfaceLost = -6,
};

struct Result {
    ResultCode code = ResultCode::Ok;
    std::string message{};

    [[nodiscard]] bool ok() const noexcept { return code == ResultCode::Ok; }
    static Result Ok() { return {}; }
    static Result Fail(ResultCode c, std::string msg) { return {c, std::move(msg)}; }
};

} // namespace nova
