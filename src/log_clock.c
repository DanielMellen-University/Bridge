#define _POSIX_C_SOURCE 200809L
#include "log_clock.h"
#include <stdio.h>
#include <time.h>
#if defined(_WIN32)
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0602
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <unistd.h>
#endif

int bridge_log_clock(struct bridge_log_stamp *stamp) {
    static unsigned sequence;
    int year, month, day, hour, minute, second, nsec;
    uint64_t nonce;
#if defined(_WIN32)
    SYSTEMTIME utc;
    FILETIME ticks;
    ULARGE_INTEGER instant;
    GetSystemTimePreciseAsFileTime(&ticks);
    if (!FileTimeToSystemTime(&ticks, &utc)) return -1;
    instant.LowPart = ticks.dwLowDateTime;
    instant.HighPart = ticks.dwHighDateTime;
    year = utc.wYear; month = utc.wMonth; day = utc.wDay;
    hour = utc.wHour; minute = utc.wMinute; second = utc.wSecond;
    nsec = (int)((instant.QuadPart % 10000000u) * 100u);
    nonce = ((uint64_t)GetCurrentProcessId() << 32) | ++sequence;
#else
    struct timespec now;
    struct tm utc;
    if (clock_gettime(CLOCK_REALTIME, &now) != 0 || !gmtime_r(&now.tv_sec, &utc)) return -1;
    year = utc.tm_year + 1900; month = utc.tm_mon + 1; day = utc.tm_mday;
    hour = utc.tm_hour; minute = utc.tm_min; second = utc.tm_sec;
    nsec = (int)now.tv_nsec;
    nonce = ((uint64_t)(unsigned)getpid() << 32) | ++sequence;
#endif
    int time_len = snprintf(stamp->time, sizeof stamp->time, "%04d-%02d-%02dT%02d:%02d:%02dZ",
                            year, month, day, hour, minute, second);
    int name_len = snprintf(stamp->name, sizeof stamp->name, "%04d%02d%02dT%02d%02d%02d.%09dZ-%016llx.entry",
                            year, month, day, hour, minute, second, nsec, (unsigned long long)nonce);
    return time_len == BRIDGE_LOG_TIME_LENGTH && name_len == BRIDGE_LOG_NAME_LENGTH &&
           bridge_log_time_ok(stamp->time, BRIDGE_LOG_TIME_LENGTH) && bridge_log_name_ok(stamp->name) ? 0 : -1;
}
