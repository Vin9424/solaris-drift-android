#pragma once

#include "Core/Types.h"

namespace nova {

enum class LogLevel : u8 {
    Verbose = 0,
    Debug,
    Info,
    Warn,
    Error,
    Fatal,
};

void LogMessage(LogLevel level, const char* tag, const char* fmt, ...);

} // namespace nova

#define NOVA_LOGV(tag, ...) ::nova::LogMessage(::nova::LogLevel::Verbose, tag, __VA_ARGS__)
#define NOVA_LOGD(tag, ...) ::nova::LogMessage(::nova::LogLevel::Debug, tag, __VA_ARGS__)
#define NOVA_LOGI(tag, ...) ::nova::LogMessage(::nova::LogLevel::Info, tag, __VA_ARGS__)
#define NOVA_LOGW(tag, ...) ::nova::LogMessage(::nova::LogLevel::Warn, tag, __VA_ARGS__)
#define NOVA_LOGE(tag, ...) ::nova::LogMessage(::nova::LogLevel::Error, tag, __VA_ARGS__)
#define NOVA_LOGF(tag, ...) ::nova::LogMessage(::nova::LogLevel::Fatal, tag, __VA_ARGS__)
