
#include "platform.h"

#include <chrono>
#include <thread>
#include <ctime>
#include <cstdio>
#include <string>

#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#include <limits.h>
#endif

int64_t mono_ms()
{
    using namespace std::chrono;

    return duration_cast<milliseconds>(
        steady_clock::now().time_since_epoch()
    ).count();
}

void sleep_ms(int64_t ms)
{
    if (ms > 0)
        std::this_thread::sleep_for(
            std::chrono::milliseconds(ms)
        );
}

long get_pid()
{
#ifdef _WIN32
    return static_cast<long>(GetCurrentProcessId());
#else
    return static_cast<long>(getpid());
#endif
}

std::string time_string()
{
    using namespace std::chrono;

    auto now = system_clock::now();
    auto ms = duration_cast<milliseconds>(
        now.time_since_epoch()
    ).count() % 1000;

    std::time_t t = system_clock::to_time_t(now);

    struct tm tm_value {};

#ifdef _WIN32
    localtime_s(&tm_value, &t);
#else
    localtime_r(&t, &tm_value);
#endif

    char buffer[64];

    std::snprintf(
        buffer,
        sizeof(buffer),
        "%04d-%02d-%02d %02d:%02d:%02d.%03lld",
        tm_value.tm_year + 1900,
        tm_value.tm_mon + 1,
        tm_value.tm_mday,
        tm_value.tm_hour,
        tm_value.tm_min,
        tm_value.tm_sec,
        static_cast<long long>(ms)
    );

    return buffer;
}

std::string self_path()
{
#ifdef _WIN32
    char buffer[MAX_PATH];

    DWORD length = GetModuleFileNameA(
        nullptr,
        buffer,
        MAX_PATH
    );

    if (length == 0 || length >= MAX_PATH)
        return "";

    return std::string(buffer, length);

#else
    char buffer[PATH_MAX];

    ssize_t length = readlink(
        "/proc/self/exe",
        buffer,
        sizeof(buffer) - 1
    );

    if (length < 0)
        return "";

    buffer[length] = '\0';

    return std::string(buffer);
#endif
}
