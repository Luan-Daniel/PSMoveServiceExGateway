#include "psgw_app.h"
#include "psgw_cli.h"
#include "psgw_client.h"
#include "psgw_log.h"
#include "psgw_version.h"

#include <signal.h>
#include <stdio.h>
#include <stdlib.h>

static psgw_client *g_cl;
static uv_signal_t g_sigint, g_sigterm;

static void on_signal(uv_signal_t *h, int signum)
{
    PSGW_INFO("client", "signal %d received, shutting down", signum);
    psgw_client_destroy(g_cl);
    uv_close((uv_handle_t *)&g_sigint, NULL);
    uv_close((uv_handle_t *)&g_sigterm, NULL);
}

int main(int argc, char **argv)
{
    psgw_cli_opt opts[] = {
        { "gateway", 'g', 0, "address of the psmsex-gateway, e.g. 192.168.0.10:9513 (required)", NULL, "", 0 },
        { "listen", 'l', 0, "local address apps connect to instead of PSMoveServiceEx", "127.0.0.1:9512", "", 0 },
        { "token", 't', 0, "shared secret configured on the gateway", NULL, "", 0 },
        { "group", 'G', 0, "device group to request (recorded by the gateway; filtering comes in a later phase)", NULL, "", 0 },
        { "log-level", 0, 0, "error, warn, info, debug or trace", "info", "", 0 },
        { "verbose", 'v', 1, "same as --log-level debug", NULL, "", 0 },
        { "quiet", 'q', 1, "same as --log-level warn", NULL, "", 0 },
    };
    const int n = (int)(sizeof(opts) / sizeof(opts[0]));
    psgw_client_config cfg;
    uv_loop_t *loop = uv_default_loop();
    int r;

    r = psgw_cli_parse(argc, argv, opts, n, "psmsex-client",
                       "Makes a remote PSMoveServiceEx (through psmsex-gateway) look local to VDM, iVRy and other PSMS clients.");
    if (r != 0)
        return r > 0 ? 0 : 2;

    psgw_app_set_verbosity(psgw_cli_get(opts, n, "log-level"),
                           psgw_cli_flag(opts, n, "verbose"), psgw_cli_flag(opts, n, "quiet"));

    cfg.gateway = psgw_cli_get(opts, n, "gateway");
    cfg.listen = psgw_cli_get(opts, n, "listen");
    cfg.token = psgw_cli_get(opts, n, "token");
    cfg.group = psgw_cli_get(opts, n, "group");
    if (!cfg.gateway) {
        fprintf(stderr, "error: --gateway is required (see --help)\n");
        return 2;
    }

    PSGW_INFO("client", "psmsex-client %s (libuv %s)", PSGW_VERSION_STRING, uv_version_string());
    r = psgw_client_create(loop, &cfg, &g_cl);
    if (r != 0) {
        PSGW_ERR("client", "cannot start: %s", uv_strerror(r));
        if (r == UV_EADDRINUSE)
            PSGW_ERR("client", "the local port is taken: close PSMoveServiceEx on this PC or pick another --listen");
        return 1;
    }

    uv_signal_init(loop, &g_sigint);
    uv_signal_start(&g_sigint, on_signal, SIGINT);
    uv_signal_init(loop, &g_sigterm);
    uv_signal_start(&g_sigterm, on_signal, SIGTERM);

    uv_run(loop, UV_RUN_DEFAULT);
    uv_loop_close(loop);
    PSGW_INFO("client", "stopped");
    return 0;
}
