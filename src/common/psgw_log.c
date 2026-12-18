#include "psgw_log.h"

#include <stdarg.h>
#include <stdio.h>
#include <time.h>

static psgw_log_level g_level = PSGW_LOG_INFO;

void psgw_log_set_level(psgw_log_level level) { g_level = level; }
psgw_log_level psgw_log_get_level(void) { return g_level; }

void psgw_log(psgw_log_level level, const char *tag, const char *fmt, ...)
{
    static const char *names[] = { "ERROR", "WARN ", "INFO ", "DEBUG", "TRACE" };
    char stamp[32];
    time_t now;
    struct tm tmv;
    va_list ap;

    if (level > g_level)
        return;

    now = time(NULL);
#if defined(_WIN32)
    localtime_s(&tmv, &now);
#else
    localtime_r(&now, &tmv);
#endif
    strftime(stamp, sizeof(stamp), "%Y-%m-%d %H:%M:%S", &tmv);

    fprintf(stderr, "%s %s [%s] ", stamp, names[level], tag);
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fputc('\n', stderr);
    fflush(stderr);
}
