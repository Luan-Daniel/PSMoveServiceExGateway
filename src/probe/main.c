/*
 * psmsex-probe: talks to a PSMoveServiceEx endpoint (the real service, or a psmsex-client
 * that impersonates it) the same way PSMS client apps do, and reports what it finds.
 * Used to validate a setup before starting VDM/SteamVR.
 */
#include "psgw_app.h"
#include "psgw_cli.h"
#include "psgw_framer.h"
#include "psgw_log.h"
#include "psgw_net.h"
#include "psgw_pb.h"
#include "psgw_version.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define REQ_GET_CONTROLLER_LIST 0
#define REQ_GET_TRACKER_LIST    19
#define REQ_GET_HMD_LIST        34
#define REQ_GET_SERVICE_VERSION 44

typedef struct {
    int request_id;
    int type;
    const char *name;
    int answered;
} probe_req;

static probe_req g_reqs[] = {
    { 1, REQ_GET_SERVICE_VERSION, "service version", 0 },
    { 2, REQ_GET_CONTROLLER_LIST, "controller list", 0 },
    { 3, REQ_GET_TRACKER_LIST, "tracker list", 0 },
    { 4, REQ_GET_HMD_LIST, "HMD list", 0 },
};
#define NREQS ((int)(sizeof(g_reqs) / sizeof(g_reqs[0])))

static uv_loop_t *g_loop;
static uv_tcp_t g_tcp;
static uv_connect_t g_creq;
static uv_udp_t g_udp;
static uv_timer_t g_timer;
static psgw_framer g_framer;
static struct sockaddr_storage g_server;
static uint64_t g_t0;
static int g_conn_id = -1;
static int g_udp_result = -1;
static int g_answers;
static int g_failed;
static int g_tcp_closed;
static int g_finished;

static double ms_since_start(void) { return (double)(uv_hrtime() - g_t0) / 1e6; }

static void finish(void)
{
    if (g_finished)
        return;
    g_finished = 1;
    uv_timer_stop(&g_timer);
    if (!uv_is_closing((uv_handle_t *)&g_tcp)) uv_close((uv_handle_t *)&g_tcp, NULL);
    if (!uv_is_closing((uv_handle_t *)&g_udp)) uv_close((uv_handle_t *)&g_udp, NULL);
    uv_close((uv_handle_t *)&g_timer, NULL);
}

static void maybe_finish(void)
{
    if (g_udp_result >= 0 && g_answers == NREQS)
        finish();
}

static size_t put_varint(uint8_t *p, uint64_t v)
{
    size_t n = 0;
    do { uint8_t b = (uint8_t)(v & 0x7F); v >>= 7; if (v) b |= 0x80; p[n++] = b; } while (v);
    return n;
}

static void send_request(const probe_req *r)
{
    uint8_t f[32];
    size_t n = 4;
    f[n++] = 0x08; n += put_varint(f + n, (uint64_t)r->request_id);
    if (r->type != 0) { f[n++] = 0x10; n += put_varint(f + n, (uint64_t)r->type); }
    psgw_frame_encode_header(f, (uint32_t)(n - 4));
    psgw_write_copy((uv_stream_t *)&g_tcp, f, n);
}

static int count_entries(const uint8_t *sub, size_t len, int print_ids, const char *label)
{
    size_t pos = 0;
    uint32_t field; unsigned wt; uint64_t v; const uint8_t *val; size_t vl;
    int count = 0;

    while (psgw_pb_next(sub, len, &pos, &field, &wt, &v, &val, &vl) == 1) {
        if (field == 1 && wt == PSGW_PB_WT_LEN) {
            uint64_t id = 0;
            psgw_pb_find_varint(val, vl, 1, &id);
            if (print_ids)
                printf("      %s id %d\n", label, (int)(int32_t)(uint32_t)id);
            count++;
        }
    }
    return count;
}

static void report_response(const probe_req *r, const uint8_t *body, size_t len)
{
    uint64_t code = 0;
    const uint8_t *sub;
    size_t sl;

    psgw_pb_find_varint(body, len, 3, &code);
    if (code != 0) {
        printf("  [FAIL] %-16s result code %d\n", r->name, (int)code);
        g_failed = 1;
        return;
    }
    switch (r->type) {
    case REQ_GET_SERVICE_VERSION:
        if (psgw_pb_find_bytes(body, len, 32, &sub, &sl) == 1 &&
            psgw_pb_find_bytes(sub, sl, 1, &sub, &sl) == 1)
            printf("  [ OK ] %-16s %.*s  (%.1f ms)\n", r->name, (int)sl, (const char *)sub, ms_since_start());
        else
            printf("  [ OK ] %-16s (empty)  (%.1f ms)\n", r->name, ms_since_start());
        break;
    case REQ_GET_CONTROLLER_LIST:
        if (psgw_pb_find_bytes(body, len, 22, &sub, &sl) != 1) { sub = body; sl = 0; }
        printf("  [ OK ] %-16s %d controller(s)  (%.1f ms)\n", r->name, count_entries(sub, sl, 0, ""), ms_since_start());
        count_entries(sub, sl, 1, "controller");
        break;
    case REQ_GET_TRACKER_LIST:
        if (psgw_pb_find_bytes(body, len, 24, &sub, &sl) != 1) { sub = body; sl = 0; }
        printf("  [ OK ] %-16s %d tracker(s)  (%.1f ms)\n", r->name, count_entries(sub, sl, 0, ""), ms_since_start());
        count_entries(sub, sl, 1, "tracker");
        break;
    case REQ_GET_HMD_LIST:
        if (psgw_pb_find_bytes(body, len, 31, &sub, &sl) != 1) { sub = body; sl = 0; }
        printf("  [ OK ] %-16s %d HMD(s)  (%.1f ms)\n", r->name, count_entries(sub, sl, 0, ""), ms_since_start());
        count_entries(sub, sl, 1, "hmd");
        break;
    }
}

static void on_udp(uv_udp_t *h, ssize_t nread, const uv_buf_t *buf, const struct sockaddr *addr, unsigned flags)
{
    if (nread == 1 && g_udp_result < 0) {
        g_udp_result = (unsigned char)buf->base[0];
        if (g_udp_result) {
            printf("  [ OK ] UDP handshake    server accepted connection id %d  (%.1f ms)\n", g_conn_id, ms_since_start());
        } else {
            printf("  [FAIL] UDP handshake    server rejected connection id %d\n", g_conn_id);
            g_failed = 1;
        }
        maybe_finish();
    }
    free(buf->base);
}

static int on_frame(void *user, const uint8_t *frame, size_t len)
{
    const uint8_t *body = frame + 4;
    size_t bl = len - 4;
    int32_t id;
    uint64_t rid = 0;
    int i;

    if (g_conn_id < 0) {
        if (psgw_pb_response_connection_id(body, bl, &id) == 1) {
            struct sockaddr_storage any;
            uint8_t d[68];
            size_t n = 4;

            g_conn_id = id;
            printf("  [ OK ] TCP handshake    connection id %d  (%.1f ms)\n", id, ms_since_start());

            /* UDP handshake exactly like the PSMS client library: framed DeviceInputDataFrame, padded. */
            memset(d, 0, sizeof(d));
            if (id != 0) { d[n++] = 0x08; n += put_varint(d + n, (uint64_t)(uint32_t)id); }
            psgw_frame_encode_header(d, (uint32_t)(n - 4));
            memset(&any, 0, sizeof(any));
            if (g_server.ss_family == AF_INET6) uv_ip6_addr("::", 0, (struct sockaddr_in6 *)&any);
            else uv_ip4_addr("0.0.0.0", 0, (struct sockaddr_in *)&any);
            uv_udp_bind(&g_udp, (struct sockaddr *)&any, 0);
            uv_udp_recv_start(&g_udp, psgw_alloc_cb, on_udp);
            psgw_udp_send_copy(&g_udp, d, sizeof(d), (struct sockaddr *)&g_server);

            for (i = 0; i < NREQS; i++)
                send_request(&g_reqs[i]);
        } else {
            printf("  [FAIL] TCP handshake    first message was not ConnectionInfo\n");
            g_failed = 1;
            finish();
            return 1;
        }
        return 0;
    }

    if (psgw_pb_find_varint(body, bl, 2, &rid) != 1)
        return 0; /* notification */
    for (i = 0; i < NREQS; i++) {
        if (g_reqs[i].request_id == (int)rid && !g_reqs[i].answered) {
            g_reqs[i].answered = 1;
            g_answers++;
            report_response(&g_reqs[i], body, bl);
        }
    }
    maybe_finish();
    return 0;
}

static void on_read(uv_stream_t *st, ssize_t nread, const uv_buf_t *buf)
{
    if (nread > 0) {
        psgw_framer_push(&g_framer, (const uint8_t *)buf->base, (size_t)nread, on_frame, NULL);
    } else if (nread < 0) {
        g_tcp_closed = 1;
        printf("  [FAIL] connection closed by the server: %s\n", uv_strerror((int)nread));
        g_failed = 1;
        finish();
    }
    free(buf->base);
}

static void on_connect(uv_connect_t *req, int status)
{
    if (status != 0) {
        printf("  [FAIL] TCP connect      %s\n", uv_strerror(status));
        g_failed = 1;
        finish();
        return;
    }
    printf("  [ OK ] TCP connect      (%.1f ms)\n", ms_since_start());
    uv_tcp_nodelay(&g_tcp, 1);
    uv_read_start((uv_stream_t *)&g_tcp, psgw_alloc_cb, on_read);
}

static void on_timeout(uv_timer_t *t)
{
    int i;
    if (g_conn_id < 0)
        printf("  [FAIL] no ConnectionInfo received before the timeout\n");
    else if (g_udp_result < 0)
        printf("  [FAIL] UDP handshake    no answer (UDP blocked by a firewall, or wrong address?)\n");
    for (i = 0; i < NREQS; i++)
        if (g_conn_id >= 0 && !g_reqs[i].answered)
            printf("  [FAIL] %-16s no answer\n", g_reqs[i].name);
    g_failed = 1;
    finish();
}

int main(int argc, char **argv)
{
    psgw_cli_opt opts[] = {
        { "server", 's', 0, "PSMoveServiceEx (or psmsex-client) address to probe", "127.0.0.1:9512", "", 0 },
        { "timeout", 0, 0, "seconds to wait for all answers", "5", "", 0 },
        { "verbose", 'v', 1, "debug logging", NULL, "", 0 },
    };
    const int n = (int)(sizeof(opts) / sizeof(opts[0]));
    char addr[PSGW_ADDRSTR_LEN];
    int r;

    r = psgw_cli_parse(argc, argv, opts, n, "psmsex-probe",
                       "Checks that a PSMoveServiceEx endpoint answers like the real service (TCP, UDP and device lists).");
    if (r != 0)
        return r > 0 ? 0 : 2;
    psgw_app_set_verbosity(NULL, psgw_cli_flag(opts, n, "verbose"), 0);

    g_loop = uv_default_loop();
    r = psgw_resolve(g_loop, psgw_cli_get(opts, n, "server"), 9512, &g_server);
    if (r != 0) {
        fprintf(stderr, "error: cannot resolve '%s': %s\n", psgw_cli_get(opts, n, "server"), uv_strerror(r));
        return 2;
    }
    psgw_addr_str((struct sockaddr *)&g_server, addr, sizeof(addr));
    printf("psmsex-probe %s: probing %s\n", PSGW_VERSION_STRING, addr);

    psgw_framer_init(&g_framer, 0);
    g_t0 = uv_hrtime();
    uv_tcp_init(g_loop, &g_tcp);
    uv_udp_init(g_loop, &g_udp);
    uv_timer_init(g_loop, &g_timer);
    uv_timer_start(&g_timer, on_timeout, (uint64_t)(atof(psgw_cli_get(opts, n, "timeout")) * 1000.0), 0);
    uv_tcp_connect(&g_creq, &g_tcp, (struct sockaddr *)&g_server, on_connect);

    uv_run(g_loop, UV_RUN_DEFAULT);
    psgw_framer_free(&g_framer);
    uv_loop_close(g_loop);

    printf("%s\n", g_failed ? "RESULT: FAIL" : "RESULT: OK");
    return g_failed ? 1 : 0;
}
