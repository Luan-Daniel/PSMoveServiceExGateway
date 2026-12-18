#ifndef PSGW_APP_H
#define PSGW_APP_H

/* Helpers shared by the two main() functions. */

#include "psgw_log.h"
#include <uv.h>
#include <stdlib.h>
#include <string.h>

static void psgw_app_set_verbosity(const char *level, int verbose, int quiet)
{
    psgw_log_level l = PSGW_LOG_INFO;
    if (level) {
        if (strcmp(level, "error") == 0) l = PSGW_LOG_ERROR;
        else if (strcmp(level, "warn") == 0) l = PSGW_LOG_WARN;
        else if (strcmp(level, "debug") == 0) l = PSGW_LOG_DEBUG;
        else if (strcmp(level, "trace") == 0) l = PSGW_LOG_TRACE;
    }
    if (verbose) l = PSGW_LOG_DEBUG;
    if (quiet) l = PSGW_LOG_WARN;
    psgw_log_set_level(l);
}

#endif
