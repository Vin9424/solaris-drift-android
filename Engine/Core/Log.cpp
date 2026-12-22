#include "Core/Log.h"

#include <cstdarg>
#include <cstdio>

#if defined(__ANDROID__)
#include <android/log.h>
#endif

namespace nova {

void LogMessage(LogLevel level, const char* tag, const char* fmt, ...) {
    char buffer[1024];
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(buffer, sizeof(buffer), fmt, args);
    va_end(args);

#if defined(__ANDROID__)
    int prio = ANDROID_LOG_INFO;
    switch (level) {
        case LogLevel::Verbose: prio = ANDROID_LOG_VERBOSE; break;
        case LogLevel::Debug:   prio = ANDROID_LOG_DEBUG; break;
        case LogLevel::Info:    prio = ANDROID_LOG_INFO; break;
        case LogLevel::Warn:    prio = ANDROID_LOG_WARN; break;
        case LogLevel::Error:   prio = ANDROID_LOG_ERROR; break;
        case LogLevel::Fatal:   prio = ANDROID_LOG_FATAL; break;
    }
    __android_log_print(prio, tag ? tag : "NOVA", "%s", buffer);
#else
    const char* levelStr = "INFO";
    switch (level) {
        case LogLevel::Verbose: levelStr = "VERB"; break;
        case LogLevel::Debug:   levelStr = "DEBG"; break;
        case LogLevel::Info:    levelStr = "INFO"; break;
        case LogLevel::Warn:    levelStr = "WARN"; break;
        case LogLevel::Error:   levelStr = "ERRO"; break;
        case LogLevel::Fatal:   levelStr = "FATL"; break;
    }
    std::fprintf(stderr, "[%s][%s] %s\n", levelStr, tag ? tag : "NOVA", buffer);
#endif
}

} // namespace nova
