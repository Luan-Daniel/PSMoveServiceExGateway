#include "psgw_app.h"
#include "psgw_cli.h"
#include "psgw_gateway.h"
#include "psgw_log.h"
#include "psgw_version.h"

#include <signal.h>
#include <stdio.h>
#include <stdlib.h>

static psgw_gateway *g_gw;
static uv_signal_t g_sigint, g_sigterm;

static void on_signal(uv_signal_t *h, int signum)
{
    PSGW_INFO("gateway", "signal %d received, shutting down", signum);
    psgw_gateway_destroy(g_gw);
    uv_close((uv_handle_t *)&g_sigint, NULL);
    uv_close((uv_handle_t *)&g_sigterm, NULL);
}

int main(int argc, char **argv)
{
    psgw_cli_opt opts[] = {
        { "listen", 'l', 0, "address the link listens on (TCP and UDP)", "0.0.0.0:9513", "", 0 },
        { "psms", 'p', 0, "address of PSMoveServiceEx on this host", "127.0.0.1:9512", "", 0 },
        { "token", 't', 0, "shared secret clients must present (empty = no authentication)", NULL, "", 0 },
        { "max-sessions", 0, 0, "maximum simultaneous client connections", "64", "", 0 },
        { "log-level", 0, 0, "error, warn, info, debug or trace", "info", "", 0 },
        { "verbose", 'v', 1, "same as --log-level debug", NULL, "", 0 },
        { "quiet", 'q', 1, "same as --log-level warn", NULL, "", 0 },
    };
    const int n = (int)(sizeof(opts) / sizeof(opts[0]));
    psgw_gateway_config cfg;
    uv_loop_t *loop = uv_default_loop();
    int r;

    r = psgw_cli_parse(argc, argv, opts, n, "psmsex-gateway",
                       "Shares the PSMoveServiceEx running on this host with psmsex-client instances on the network.");
    if (r != 0)
        return r > 0 ? 0 : 2;

    psgw_app_set_verbosity(psgw_cli_get(opts, n, "log-level"),
                           psgw_cli_flag(opts, n, "verbose"), psgw_cli_flag(opts, n, "quiet"));

    cfg.listen = psgw_cli_get(opts, n, "listen");
    cfg.psms = psgw_cli_get(opts, n, "psms");
    cfg.token = psgw_cli_get(opts, n, "token");
    cfg.max_sessions = (unsigned)strtoul(psgw_cli_get(opts, n, "max-sessions"), NULL, 10);
    cfg.hello_timeout_ms = 0;

    PSGW_INFO("gateway", "psmsex-gateway %s (libuv %s)", PSGW_VERSION_STRING, uv_version_string());
    r = psgw_gateway_create(loop, &cfg, &g_gw);
    if (r != 0) {
        PSGW_ERR("gateway", "cannot start: %s (is another program using the port?)", uv_strerror(r));
        return 1;
    }
    if (!cfg.token)
        PSGW_WARN("gateway", "no --token set: any host on the network can use this gateway");

    uv_signal_init(loop, &g_sigint);
    uv_signal_start(&g_sigint, on_signal, SIGINT);
    uv_signal_init(loop, &g_sigterm);
    uv_signal_start(&g_sigterm, on_signal, SIGTERM);

    uv_run(loop, UV_RUN_DEFAULT);
    uv_loop_close(loop);
    PSGW_INFO("gateway", "stopped");
    return 0;
}
