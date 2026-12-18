/*
 * End-to-end test: fake app(s) -> psmsex-client -> psmsex-gateway -> fake PSMoveServiceEx,
 * all on one libuv loop over 127.0.0.1. The fake PSMS mimics the real handshake:
 * ConnectionInfo over TCP, UDP connection result byte, then UDP output data frames.
 */
#include "psgw_client.h"
#include "psgw_gateway.h"
#include "psgw_framer.h"
#include "psgw_log.h"
#include "psgw_net.h"
#include "psgw_pb.h"
#include "test_util.h"

#include <uv.h>

#define OUT_FRAME_SIZE 504 /* HEADER_SIZE + MAX_OUTPUT_DATA_FRAME_MESSAGE_SIZE, as PSMS sends */
#define NUM_APPS 3

/* ---------------- fake PSMoveServiceEx ---------------- */

typedef struct fake_conn {
    uv_tcp_t tcp;
    int id;
    int udp_bound;
    struct sockaddr_storage udp_ep;
    psgw_framer framer;
    struct fake_psms *psms;
} fake_conn;

typedef struct fake_psms {
    uv_tcp_t listener;
    uv_udp_t udp;
    int port;
    int next_id;
    fake_conn *conns[16];
    int nconns;
    int requests_echoed;
} fake_psms;

static void free_on_close(uv_handle_t *h) { free(h->data); }
static void noop_close(uv_handle_t *h) { (void)h; }

static int psms_on_frame(void *user, const uint8_t *frame, size_t len)
{
    fake_conn *c = (fake_conn *)user;
    c->psms->requests_echoed++;
    psgw_write_copy((uv_stream_t *)&c->tcp, frame, len); /* echo as the "response" */
    return 0;
}

static void psms_conn_closed(uv_handle_t *h)
{
    fake_conn *c = (fake_conn *)h->data;
    int i;
    for (i = 0; i < c->psms->nconns; i++)
        if (c->psms->conns[i] == c) c->psms->conns[i] = NULL;
    psgw_framer_free(&c->framer);
    free(c);
}

static void psms_on_read(uv_stream_t *st, ssize_t nread, const uv_buf_t *buf)
{
    fake_conn *c = (fake_conn *)st->data;
    if (nread > 0)
        psgw_framer_push(&c->framer, (const uint8_t *)buf->base, (size_t)nread, psms_on_frame, c);
    else if (nread < 0 && !uv_is_closing((uv_handle_t *)st))
        uv_close((uv_handle_t *)st, psms_conn_closed);
    free(buf->base);
}

static void psms_on_accept(uv_stream_t *server, int status)
{
    fake_psms *p = (fake_psms *)server->data;
    fake_conn *c = (fake_conn *)calloc(1, sizeof(*c));
    unsigned char f[64];
    size_t n;

    CHECK_EQ_INT(status, 0);
    c->psms = p;
    c->id = p->next_id++;
    psgw_framer_init(&c->framer, 0);
    uv_tcp_init(server->loop, &c->tcp);
    c->tcp.data = c;
    uv_accept(server, (uv_stream_t *)&c->tcp);
    p->conns[p->nconns++] = c;
    n = build_conninfo_frame(f, c->id);
    psgw_write_copy((uv_stream_t *)&c->tcp, f, n);
    uv_read_start((uv_stream_t *)&c->tcp, psgw_alloc_cb, psms_on_read);
}

static void psms_send_output_frame(fake_psms *p, fake_conn *c)
{
    unsigned char d[OUT_FRAME_SIZE];
    memset(d, 0, sizeof(d));
    /* body: device_category=HMD(2) (field 1) + a marker byte we can check (field 15 varint = id+100) */
    d[3] = 4;
    d[4] = 0x08; d[5] = 0x02; d[6] = 0x78; d[7] = (unsigned char)(c->id + 100);
    psgw_udp_send_copy(&p->udp, d, sizeof(d), (const struct sockaddr *)&c->udp_ep);
}

static void psms_on_udp(uv_udp_t *h, ssize_t nread, const uv_buf_t *buf, const struct sockaddr *addr, unsigned flags)
{
    fake_psms *p = (fake_psms *)h->data;
    int32_t id;
    int i;

    if (nread > 0 && addr && psgw_pb_input_frame_connection_id((const uint8_t *)buf->base, (size_t)nread, &id) == 0) {
        fake_conn *c = NULL;
        for (i = 0; i < p->nconns; i++)
            if (p->conns[i] && p->conns[i]->id == id) c = p->conns[i];
        if (c && !c->udp_bound) {
            unsigned char yes = 1;
            c->udp_bound = 1;
            memcpy(&c->udp_ep, addr, psgw_addr_len(addr));
            psgw_udp_send_copy(&p->udp, &yes, 1, addr);
            psms_send_output_frame(p, c);
        } else if (c) {
            psms_send_output_frame(p, c);
        } else {
            unsigned char no = 0;
            psgw_udp_send_copy(&p->udp, &no, 1, addr);
        }
    }
    free(buf->base);
}

static void psms_start(uv_loop_t *loop, fake_psms *p)
{
    struct sockaddr_in a;
    struct sockaddr_storage bound;
    int len = sizeof(bound);

    memset(p, 0, sizeof(*p));
    uv_ip4_addr("127.0.0.1", 0, &a);
    uv_tcp_init(loop, &p->listener);
    p->listener.data = p;
    CHECK_EQ_INT(uv_tcp_bind(&p->listener, (struct sockaddr *)&a, 0), 0);
    CHECK_EQ_INT(uv_listen((uv_stream_t *)&p->listener, 16, psms_on_accept), 0);
    uv_tcp_getsockname(&p->listener, (struct sockaddr *)&bound, &len);
    p->port = ntohs(((struct sockaddr_in *)&bound)->sin_port);
    a.sin_port = htons((unsigned short)p->port);
    uv_udp_init(loop, &p->udp);
    p->udp.data = p;
    CHECK_EQ_INT(uv_udp_bind(&p->udp, (struct sockaddr *)&a, 0), 0);
    uv_udp_recv_start(&p->udp, psgw_alloc_cb, psms_on_udp);
}

static void psms_stop(fake_psms *p)
{
    int i;
    for (i = 0; i < p->nconns; i++)
        if (p->conns[i] && !uv_is_closing((uv_handle_t *)&p->conns[i]->tcp))
            uv_close((uv_handle_t *)&p->conns[i]->tcp, psms_conn_closed);
    uv_close((uv_handle_t *)&p->listener, noop_close);
    uv_close((uv_handle_t *)&p->udp, noop_close);
}

/* ---------------- fake PSMS client app ---------------- */

typedef struct {
    int index;
    uv_loop_t *loop;
    int client_port;
    uv_tcp_t tcp;
    uv_connect_t creq;
    uv_udp_t udp;
    int udp_inited;
    psgw_framer framer;
    int conn_id;
    int got_conninfo;
    int got_udp_result;
    int udp_ok;
    int tcp_ok;
    int eof;
    int closed;
} fake_app;

static fake_app g_apps[NUM_APPS];
static int g_num_apps;
static uv_timer_t g_timeout, g_poll;
static int g_timed_out;
static int (*g_done_fn)(void);

static void app_send_request(fake_app *a)
{
    unsigned char f[16] = { 0, 0, 0, 5, 'R', 'E', 'Q', 0, 0 };
    f[7] = (unsigned char)('0' + a->index);
    psgw_write_copy((uv_stream_t *)&a->tcp, f, 9);
}

static void app_on_udp(uv_udp_t *h, ssize_t nread, const uv_buf_t *buf, const struct sockaddr *addr, unsigned flags)
{
    fake_app *a = (fake_app *)h->data;
    if (nread > 0) {
        const unsigned char *d = (const unsigned char *)buf->base;
        if (!a->got_udp_result) {
            CHECK_EQ_INT(nread, 1);
            CHECK_EQ_INT(d[0], 1);
            a->got_udp_result = 1;
        } else if (!a->udp_ok) {
            uint64_t marker = 0;
            CHECK_EQ_INT(nread, OUT_FRAME_SIZE);
            CHECK_EQ_INT(psgw_pb_find_varint(d + 4, psgw_frame_decode_header(d), 15, &marker), 1);
            CHECK_EQ_INT((int)marker, a->conn_id + 100); /* routed to the right app */
            a->udp_ok = 1;
            app_send_request(a);
        }
    }
    free(buf->base);
}

static int app_on_frame(void *user, const uint8_t *frame, size_t len)
{
    fake_app *a = (fake_app *)user;
    if (!a->got_conninfo) {
        int32_t id;
        CHECK_EQ_INT(psgw_pb_response_connection_id(frame + 4, len - 4, &id), 1);
        a->conn_id = id;
        a->got_conninfo = 1;
        {
            struct sockaddr_in local, server;
            unsigned char d[68];
            size_t n = build_input_frame(d, a->conn_id, 0, sizeof(d));
            uv_ip4_addr("127.0.0.1", 0, &local);
            uv_ip4_addr("127.0.0.1", a->client_port, &server);
            uv_udp_init(a->loop, &a->udp);
            a->udp.data = a;
            a->udp_inited = 1;
            uv_udp_bind(&a->udp, (struct sockaddr *)&local, 0);
            uv_udp_recv_start(&a->udp, psgw_alloc_cb, app_on_udp);
            psgw_udp_send_copy(&a->udp, d, n, (struct sockaddr *)&server);
        }
    } else {
        CHECK_EQ_INT(len, 9);
        CHECK(memcmp(frame + 4, "REQ", 3) == 0);
        CHECK_EQ_INT(frame[7], '0' + a->index);
        a->tcp_ok = 1;
    }
    return 0;
}

static void app_on_read(uv_stream_t *st, ssize_t nread, const uv_buf_t *buf)
{
    fake_app *a = (fake_app *)st->data;
    if (nread > 0)
        psgw_framer_push(&a->framer, (const uint8_t *)buf->base, (size_t)nread, app_on_frame, a);
    else if (nread < 0)
        a->eof = 1;
    free(buf->base);
}

static void app_on_connect(uv_connect_t *req, int status)
{
    fake_app *a = (fake_app *)req->data;
    CHECK_EQ_INT(status, 0);
    if (status == 0)
        uv_read_start((uv_stream_t *)&a->tcp, psgw_alloc_cb, app_on_read);
    else
        a->eof = 1;
}

static void app_start(uv_loop_t *loop, fake_app *a, int index, int client_port)
{
    struct sockaddr_in s;
    memset(a, 0, sizeof(*a));
    a->index = index;
    a->loop = loop;
    a->client_port = client_port;
    psgw_framer_init(&a->framer, 0);
    uv_tcp_init(loop, &a->tcp);
    a->tcp.data = a;
    a->creq.data = a;
    uv_ip4_addr("127.0.0.1", client_port, &s);
    uv_tcp_connect(&a->creq, &a->tcp, (struct sockaddr *)&s, app_on_connect);
}

static void app_stop(fake_app *a)
{
    if (!uv_is_closing((uv_handle_t *)&a->tcp))
        uv_close((uv_handle_t *)&a->tcp, noop_close);
    if (a->udp_inited && !uv_is_closing((uv_handle_t *)&a->udp))
        uv_close((uv_handle_t *)&a->udp, noop_close);
}

/* ---------------- harness ---------------- */

static void on_timeout(uv_timer_t *t) { g_timed_out = 1; uv_stop(t->loop); }
static void on_poll(uv_timer_t *t) { if (g_done_fn()) uv_stop(t->loop); }

static int all_apps_ok(void)
{
    int i;
    for (i = 0; i < g_num_apps; i++)
        if (!g_apps[i].udp_ok || !g_apps[i].tcp_ok) return 0;
    return 1;
}

static int all_apps_eof(void)
{
    int i;
    for (i = 0; i < g_num_apps; i++)
        if (!g_apps[i].eof) return 0;
    return 1;
}

static void walk_cb(uv_handle_t *h, void *arg)
{
    (void)arg;
    fprintf(stderr, "   leaked handle type %s\n", uv_handle_type_name(uv_handle_get_type(h)));
}

typedef struct {
    const char *gw_token;
    const char *cl_token;
    int psms_running;
    int napps;
    int expect_ok;
} scenario;

static void run_scenario(const char *name, const scenario *sc)
{
    uv_loop_t loop;
    fake_psms psms = { 0 };
    psgw_gateway *gw = NULL;
    psgw_client *cl = NULL;
    psgw_gateway_config gcfg;
    psgw_client_config ccfg;
    char psms_addr[64], gw_addr[64];
    int i;

    fprintf(stderr, "-- scenario: %s\n", name);
    uv_loop_init(&loop);
    g_timed_out = 0;

    if (sc->psms_running) {
        psms_start(&loop, &psms);
        snprintf(psms_addr, sizeof(psms_addr), "127.0.0.1:%d", psms.port);
    } else {
        /* Grab a free port and release it, so nothing listens there. */
        uv_tcp_t tmp;
        struct sockaddr_in a;
        struct sockaddr_storage b;
        int len = sizeof(b);
        uv_ip4_addr("127.0.0.1", 0, &a);
        uv_tcp_init(&loop, &tmp);
        uv_tcp_bind(&tmp, (struct sockaddr *)&a, 0);
        uv_tcp_getsockname(&tmp, (struct sockaddr *)&b, &len);
        snprintf(psms_addr, sizeof(psms_addr), "127.0.0.1:%d", ntohs(((struct sockaddr_in *)&b)->sin_port));
        uv_close((uv_handle_t *)&tmp, noop_close);
        uv_run(&loop, UV_RUN_NOWAIT);
    }

    memset(&gcfg, 0, sizeof(gcfg));
    gcfg.listen = "127.0.0.1:0";
    gcfg.psms = psms_addr;
    gcfg.token = sc->gw_token;
    CHECK_EQ_INT(psgw_gateway_create(&loop, &gcfg, &gw), 0);
    if (!gw) return;
    snprintf(gw_addr, sizeof(gw_addr), "127.0.0.1:%d", psgw_gateway_port(gw));

    memset(&ccfg, 0, sizeof(ccfg));
    ccfg.listen = "127.0.0.1:0";
    ccfg.gateway = gw_addr;
    ccfg.token = sc->cl_token;
    ccfg.group = "test";
    CHECK_EQ_INT(psgw_client_create(&loop, &ccfg, &cl), 0);
    if (!cl) return;

    g_num_apps = sc->napps;
    for (i = 0; i < g_num_apps; i++)
        app_start(&loop, &g_apps[i], i, psgw_client_port(cl));

    g_done_fn = sc->expect_ok ? all_apps_ok : all_apps_eof;
    uv_timer_init(&loop, &g_timeout);
    uv_timer_start(&g_timeout, on_timeout, 10000, 0);
    uv_timer_init(&loop, &g_poll);
    uv_timer_start(&g_poll, on_poll, 5, 5);

    uv_run(&loop, UV_RUN_DEFAULT);

    CHECK(!g_timed_out);
    if (sc->expect_ok) {
        CHECK(all_apps_ok());
        CHECK_EQ_INT(psgw_gateway_session_count(gw), g_num_apps);
        CHECK_EQ_INT(psgw_client_session_count(cl), g_num_apps);
        CHECK_EQ_INT(psms.requests_echoed, g_num_apps);
        for (i = 0; i < g_num_apps; i++)
            CHECK(!g_apps[i].eof);
    } else {
        CHECK(all_apps_eof());
        for (i = 0; i < g_num_apps; i++)
            CHECK(!g_apps[i].got_conninfo);
    }
    if (g_timed_out) {
        for (i = 0; i < g_num_apps; i++)
            fprintf(stderr, "   app %d: conninfo=%d id=%d udp_result=%d udp_ok=%d tcp_ok=%d eof=%d\n", i,
                    g_apps[i].got_conninfo, g_apps[i].conn_id, g_apps[i].got_udp_result,
                    g_apps[i].udp_ok, g_apps[i].tcp_ok, g_apps[i].eof);
    }

    /* Teardown, then make sure every handle was released. */
    for (i = 0; i < g_num_apps; i++) {
        app_stop(&g_apps[i]);
    }
    psgw_client_destroy(cl);
    psgw_gateway_destroy(gw);
    if (sc->psms_running)
        psms_stop(&psms);
    uv_close((uv_handle_t *)&g_timeout, noop_close);
    uv_close((uv_handle_t *)&g_poll, noop_close);
    uv_run(&loop, UV_RUN_DEFAULT);
    for (i = 0; i < g_num_apps; i++)
        psgw_framer_free(&g_apps[i].framer);
    {
        int r = uv_loop_close(&loop);
        CHECK_EQ_INT(r, 0);
        if (r != 0)
            uv_walk(&loop, walk_cb, NULL);
    }
}

int main(void)
{
    scenario ok = { "secret", "secret", 1, NUM_APPS, 1 };
    scenario noauth = { NULL, NULL, 1, 1, 1 };
    scenario badtoken = { "secret", "wrong", 1, 2, 0 };
    scenario nopsms = { NULL, NULL, 0, 1, 0 };

    if (getenv("PSGW_TEST_VERBOSE"))
        psgw_log_set_level(PSGW_LOG_DEBUG);
    else
        psgw_log_set_level(PSGW_LOG_WARN);

    run_scenario("three apps through client and gateway with token", &ok);
    run_scenario("no authentication configured", &noauth);
    run_scenario("wrong token is refused", &badtoken);
    run_scenario("PSMoveServiceEx not running on the gateway host", &nopsms);
    (void)free_on_close;
    return test_summary("test_e2e");
}
