#ifndef PSGW_LOG_H
#define PSGW_LOG_H

typedef enum {
    PSGW_LOG_ERROR = 0,
    PSGW_LOG_WARN  = 1,
    PSGW_LOG_INFO  = 2,
    PSGW_LOG_DEBUG = 3,
    PSGW_LOG_TRACE = 4
} psgw_log_level;

void psgw_log_set_level(psgw_log_level level);
psgw_log_level psgw_log_get_level(void);

#if defined(__GNUC__) || defined(__clang__)
__attribute__((format(printf, 3, 4)))
#endif
void psgw_log(psgw_log_level level, const char *tag, const char *fmt, ...);

#define PSGW_ERR(tag, ...)   psgw_log(PSGW_LOG_ERROR, tag, __VA_ARGS__)
#define PSGW_WARN(tag, ...)  psgw_log(PSGW_LOG_WARN, tag, __VA_ARGS__)
#define PSGW_INFO(tag, ...)  psgw_log(PSGW_LOG_INFO, tag, __VA_ARGS__)
#define PSGW_DEBUG(tag, ...) do { if (psgw_log_get_level() >= PSGW_LOG_DEBUG) psgw_log(PSGW_LOG_DEBUG, tag, __VA_ARGS__); } while (0)
#define PSGW_TRACE(tag, ...) do { if (psgw_log_get_level() >= PSGW_LOG_TRACE) psgw_log(PSGW_LOG_TRACE, tag, __VA_ARGS__); } while (0)

#endif
