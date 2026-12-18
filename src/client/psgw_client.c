#include "psgw_client.h"
#include "psgw_framer.h"
#include "psgw_link.h"
#include "psgw_log.h"
#include "psgw_net.h"
#include "psgw_pb.h"

#include <stdlib.h>
#include <string.h>

#define TAG "client"
#define MAX_PENDING_BYTES (1u * 1024u * 1024u)
#define MAX_WRITE_QUEUE   (8u * 1024u * 1024u)

typedef enum { CS_CONNECTING, CS_HELLO_SENT, CS_RELAY, CS_CLOSING } cl_state;

typedef struct cl_session cl_session;

struct psgw_client {
    uv_loop_t *loop;
    uv_tcp_t listener;
    uv_udp_t local_udp;       /* impersonates the PSMS UDP port */
    struct sockaddr_storage gw_addr;
    char gw_str[PSGW_ADDRSTR_LEN];
    char token[PSGW_LINK_MAX_TOKEN + 1];
    char group[PSGW_LINK_MAX_GROUP + 1];
    int port;
    int open_handles;
    int destroying;
    unsigned session_count;
    unsigned next_session_id;
    cl_session *sessions;
};

struct cl_session {
    cl_session *next, *prev;
    psgw_client *cl;
    unsigned id;
    cl_state state;
    int open_handles;

    uv_tcp_t app;             /* local PSMS client (VDM, iVRy, ...) */
    uv_tcp_t gw;              /* link to the gateway */
    uv_connect_t gw_req;
    uv_udp_t udp_gw;          /* one per session so gateway replies route back to the right app */
    int gw_inited, udp_inited;

    psgw_bytes ack;
    psgw_bytes pending_gw;    /* app frames received before the gateway accepted us */
    psgw_framer app_framer;
    psgw_framer gw_framer;

    char app_str[PSGW_ADDRSTR_LEN];
    int has_conn_id;
    int32_t conn_id;
    int app_udp_bound;
    struct sockaddr_storage app_udp;
};

static void session_close(cl_session *s, const char *why);
static void cl_maybe_free(psgw_client *c);

/* ---------- session lifetime ---------- */

static void on_session_handle_closed(uv_handle_t *h)
{
    cl_session *s = (cl_session *)h->data;
    if (--s->open_handles == 0) {
        psgw_client *c = s->cl;
        psgw_bytes_free(&s->ack);
        psgw_bytes_free(&s->pending_gw);
        psgw_framer_free(&s->app_framer);
        psgw_framer_free(&s->gw_framer);
        free(s);
        c->session_count--;
        cl_maybe_free(c);
    }
}

static void close_handle(uv_handle_t *h)
{
    if (!uv_is_closing(h))
        uv_close(h, on_session_handle_closed);
}

static void session_close(cl_session *s, const char *why)
{
    psgw_client *c = s->cl;

    if (s->state == CS_CLOSING)
        return;
    s->state = CS_CLOSING;
    PSGW_INFO(TAG, "session %u (%s) closed: %s", s->id, s->app_str, why);

    if (s->prev) s->prev->next = s->next; else c->sessions = s->next;
    if (s->next) s->next->prev = s->prev;
    s->next = s->prev = NULL;

    close_handle((uv_handle_t *)&s->app);
    if (s->gw_inited) close_handle((uv_handle_t *)&s->gw);
    if (s->udp_inited) close_handle((uv_handle_t *)&s->udp_gw);
}

static int stream_write(cl_session *s, uv_stream_t *st, const uint8_t *data, size_t len)
{
    if (uv_stream_get_write_queue_size(st) > MAX_WRITE_QUEUE) {
        session_close(s, "peer is not reading (write queue overflow)");
        return -1;
    }
    if (psgw_write_copy(st, data, len) != 0) {
        session_close(s, "write failed");
        return -1;
    }
    return 0;
}

/* ---------- gateway -> app (TCP) ---------- */

static int on_gw_frame(void *user, const uint8_t *frame, size_t len)
{
    cl_session *s = (cl_session *)user;

    if (!s->has_conn_id) {
        int32_t id;
        int r = psgw_pb_response_connection_id(frame + PSGW_FRAME_HEADER_SIZE,
                                               len - PSGW_FRAME_HEADER_SIZE, &id);
        if (r == 1) {
            s->has_conn_id = 1;
            s->conn_id = id;
            PSGW_INFO(TAG, "session %u: remote PSMS connection id %d", s->id, (int)id);
        }
    }
    /* The id is recorded before forwarding, so the app's first UDP datagram always finds its session. */
    return stream_write(s, (uv_stream_t *)&s->app, frame, len) == 0 ? 0 : 1;
}

static void on_gw_read(uv_stream_t *st, ssize_t nread, const uv_buf_t *buf)
{
    cl_session *s = (cl_session *)st->data;

    if (nread > 0) {
        const uint8_t *data = (const uint8_t *)buf->base;
        size_t n = (size_t)nread;

        if (s->state == CS_HELLO_SENT) {
            psgw_link_status status;
            int r;

            if (psgw_bytes_append(&s->ack, data, n) != 0) {
                session_close(s, "out of memory");
                goto done;
            }
            r = psgw_link_decode_ack(s->ack.data, s->ack.len, &status);
            if (r == 0)
                goto done;
            if (r < 0) {
                session_close(s, "gateway sent an invalid reply (is this really a psmsex-gateway?)");
                goto done;
            }
            if (status != PSGW_LINK_OK) {
                PSGW_ERR(TAG, "gateway %s refused the session: %s", s->cl->gw_str,
                         psgw_link_status_str(status));
                session_close(s, psgw_link_status_str(status));
                goto done;
            }
            s->state = CS_RELAY;
            PSGW_INFO(TAG, "session %u: gateway accepted, relaying", s->id);
            if (s->pending_gw.len) {
                if (stream_write(s, (uv_stream_t *)&s->gw, s->pending_gw.data, s->pending_gw.len) != 0)
                    goto done;
                psgw_bytes_free(&s->pending_gw);
            }
            data = s->ack.data + r;
            n = s->ack.len - (size_t)r;
            if (n > 0 && psgw_framer_push(&s->gw_framer, data, n, on_gw_frame, s) < 0)
                session_close(s, "invalid frame from gateway");
            psgw_bytes_free(&s->ack);
        } else if (s->state == CS_RELAY) {
            if (psgw_framer_push(&s->gw_framer, data, n, on_gw_frame, s) < 0)
                session_close(s, "invalid frame from gateway");
        }
    } else if (nread < 0) {
        session_close(s, nread == UV_EOF ? "gateway closed the connection" : uv_strerror((int)nread));
    }
done:
    free(buf->base);
}

/* ---------- app -> gateway (TCP) ---------- */

static int on_app_frame(void *user, const uint8_t *frame, size_t len)
{
    cl_session *s = (cl_session *)user;

    if (s->state == CS_RELAY)
        return stream_write(s, (uv_stream_t *)&s->gw, frame, len) == 0 ? 0 : 1;
    if (s->pending_gw.len + len > MAX_PENDING_BYTES || psgw_bytes_append(&s->pending_gw, frame, len) != 0) {
        session_close(s, "too much data before the gateway was ready");
        return 1;
    }
    return 0;
}

static void on_app_read(uv_stream_t *st, ssize_t nread, const uv_buf_t *buf)
{
    cl_session *s = (cl_session *)st->data;

    if (nread > 0) {
        if (s->state != CS_CLOSING &&
            psgw_framer_push(&s->app_framer, (const uint8_t *)buf->base, (size_t)nread, on_app_frame, s) < 0)
            session_close(s, "invalid frame from local app");
    } else if (nread < 0) {
        session_close(s, nread == UV_EOF ? "local app disconnected" : uv_strerror((int)nread));
    }
    free(buf->base);
}

/* ---------- gateway -> app (UDP) ---------- */

static void on_udp_gw_recv(uv_udp_t *h, ssize_t nread, const uv_buf_t *buf,
                           const struct sockaddr *addr, unsigned flags)
{
    cl_session *s = (cl_session *)h->data;

    if (nread > 0 && addr && !(flags & UV_UDP_PARTIAL) && s->state == CS_RELAY && s->app_udp_bound &&
        psgw_same_ip(addr, (const struct sockaddr *)&s->cl->gw_addr)) {
        psgw_udp_send_copy(&s->cl->local_udp, buf->base, (size_t)nread,
                           (const struct sockaddr *)&s->app_udp);
    }
    free(buf->base);
}

/* ---------- connection to the gateway ---------- */

static void on_gw_connected(uv_connect_t *req, int status)
{
    cl_session *s = (cl_session *)req->data;
    psgw_client *c = s->cl;
    uint8_t hello[PSGW_LINK_HELLO_FIXED + PSGW_LINK_MAX_TOKEN + PSGW_LINK_MAX_GROUP];
    struct sockaddr_storage bind_addr;
    size_t n;

    if (s->state == CS_CLOSING)
        return;
    if (status != 0) {
        PSGW_ERR(TAG, "cannot reach gateway %s: %s", c->gw_str, uv_strerror(status));
        session_close(s, "gateway unreachable");
        return;
    }
    uv_tcp_nodelay(&s->gw, 1);

    memset(&bind_addr, 0, sizeof(bind_addr));
    if (c->gw_addr.ss_family == AF_INET6)
        uv_ip6_addr("::", 0, (struct sockaddr_in6 *)&bind_addr);
    else
        uv_ip4_addr("0.0.0.0", 0, (struct sockaddr_in *)&bind_addr);
    if (uv_udp_init(c->loop, &s->udp_gw) != 0) {
        session_close(s, "udp init failed");
        return;
    }
    s->udp_gw.data = s;
    s->udp_inited = 1;
    s->open_handles++;
    if (uv_udp_bind(&s->udp_gw, (const struct sockaddr *)&bind_addr, 0) != 0 ||
        uv_udp_recv_start(&s->udp_gw, psgw_alloc_cb, on_udp_gw_recv) != 0) {
        session_close(s, "udp bind failed");
        return;
    }

    n = psgw_link_encode_hello(hello, sizeof(hello), c->token, c->group);
    s->state = CS_HELLO_SENT;
    if (n == 0 || stream_write(s, (uv_stream_t *)&s->gw, hello, n) != 0) {
        session_close(s, "could not send hello");
        return;
    }
    if (uv_read_start((uv_stream_t *)&s->gw, psgw_alloc_cb, on_gw_read) != 0)
        session_close(s, "read failed");
}

static void on_new_app(uv_stream_t *server, int status)
{
    psgw_client *c = (psgw_client *)server->data;
    cl_session *s;
    struct sockaddr_storage peer;
    int namelen = (int)sizeof(peer);
    int r;

    if (status != 0) {
        PSGW_WARN(TAG, "accept error: %s", uv_strerror(status));
        return;
    }
    s = (cl_session *)calloc(1, sizeof(*s));
    if (!s)
        return;
    s->cl = c;
    s->id = ++c->next_session_id;
    s->state = CS_CONNECTING;
    psgw_framer_init(&s->app_framer, 0);
    psgw_framer_init(&s->gw_framer, 0);
    uv_tcp_init(c->loop, &s->app);
    s->app.data = s;
    s->open_handles = 1;
    c->session_count++;
    strcpy(s->app_str, "?");

    s->next = c->sessions;
    if (c->sessions) c->sessions->prev = s;
    c->sessions = s;

    if (uv_accept(server, (uv_stream_t *)&s->app) != 0) {
        session_close(s, "accept failed");
        return;
    }
    if (uv_tcp_getpeername(&s->app, (struct sockaddr *)&peer, &namelen) == 0)
        psgw_addr_str((struct sockaddr *)&peer, s->app_str, sizeof(s->app_str));
    uv_tcp_nodelay(&s->app, 1);
    PSGW_INFO(TAG, "session %u: local app connected from %s, opening link to %s",
              s->id, s->app_str, c->gw_str);

    uv_tcp_init(c->loop, &s->gw);
    s->gw.data = s;
    s->gw_inited = 1;
    s->open_handles++;
    s->gw_req.data = s;
    r = uv_tcp_connect(&s->gw_req, &s->gw, (const struct sockaddr *)&c->gw_addr, on_gw_connected);
    if (r != 0) {
        session_close(s, uv_strerror(r));
        return;
    }
    if (uv_read_start((uv_stream_t *)&s->app, psgw_alloc_cb, on_app_read) != 0)
        session_close(s, "read failed");
}

/* ---------- app -> gateway (UDP) ---------- */

static void on_local_udp_recv(uv_udp_t *h, ssize_t nread, const uv_buf_t *buf,
                              const struct sockaddr *addr, unsigned flags)
{
    psgw_client *c = (psgw_client *)h->data;
    cl_session *s;
    int32_t conn_id;

    if (nread <= 0 || !addr || (flags & UV_UDP_PARTIAL))
        goto done;
    if (psgw_pb_input_frame_connection_id((const uint8_t *)buf->base, (size_t)nread, &conn_id) != 0) {
        PSGW_DEBUG(TAG, "dropping malformed datagram from local app");
        goto done;
    }
    for (s = c->sessions; s; s = s->next) {
        if (s->state == CS_RELAY && s->has_conn_id && s->conn_id == conn_id)
            break;
    }
    if (!s) {
        PSGW_DEBUG(TAG, "dropping datagram for unknown connection id %d", (int)conn_id);
        goto done;
    }
    if (!s->app_udp_bound || !psgw_same_endpoint(addr, (const struct sockaddr *)&s->app_udp)) {
        char from[PSGW_ADDRSTR_LEN];
        memcpy(&s->app_udp, addr, psgw_addr_len(addr));
        s->app_udp_bound = 1;
        psgw_addr_str(addr, from, sizeof(from));
        PSGW_INFO(TAG, "session %u: local app UDP endpoint %s", s->id, from);
    }
    psgw_udp_send_copy(&s->udp_gw, buf->base, (size_t)nread, (const struct sockaddr *)&c->gw_addr);

done:
    free(buf->base);
}

/* ---------- client lifetime ---------- */

static void cl_maybe_free(psgw_client *c)
{
    if (c->destroying && c->open_handles == 0 && c->session_count == 0)
        free(c);
}

static void on_cl_handle_closed(uv_handle_t *h)
{
    psgw_client *c = (psgw_client *)h->data;
    c->open_handles--;
    cl_maybe_free(c);
}

int psgw_client_create(uv_loop_t *loop, const psgw_client_config *cfg, psgw_client **out)
{
    psgw_client *c;
    struct sockaddr_storage listen_addr, bound = { 0 };
    int namelen = (int)sizeof(bound);
    char a[PSGW_ADDRSTR_LEN];
    int r;

    *out = NULL;
    if (!cfg->gateway || !*cfg->gateway)
        return UV_EINVAL;
    if ((cfg->token && strlen(cfg->token) > PSGW_LINK_MAX_TOKEN) ||
        (cfg->group && strlen(cfg->group) > PSGW_LINK_MAX_GROUP))
        return UV_EINVAL;

    c = (psgw_client *)calloc(1, sizeof(*c));
    if (!c)
        return UV_ENOMEM;
    c->loop = loop;
    if (cfg->token) strcpy(c->token, cfg->token);
    if (cfg->group) strcpy(c->group, cfg->group);

    r = psgw_resolve(loop, cfg->listen ? cfg->listen : "127.0.0.1", PSGW_PSMS_DEFAULT_PORT, &listen_addr);
    if (r == 0)
        r = psgw_resolve(loop, cfg->gateway, PSGW_LINK_DEFAULT_PORT, &c->gw_addr);
    if (r != 0) {
        free(c);
        return r;
    }
    psgw_addr_str((struct sockaddr *)&c->gw_addr, c->gw_str, sizeof(c->gw_str));

    uv_tcp_init(loop, &c->listener);
    c->listener.data = c;
    c->open_handles++;
    uv_udp_init(loop, &c->local_udp);
    c->local_udp.data = c;
    c->open_handles++;

    r = uv_tcp_bind(&c->listener, (const struct sockaddr *)&listen_addr, 0);
    if (r == 0)
        r = uv_listen((uv_stream_t *)&c->listener, 16, on_new_app);
    if (r == 0)
        r = uv_tcp_getsockname(&c->listener, (struct sockaddr *)&bound, &namelen);
    if (r == 0) {
        if (bound.ss_family == AF_INET)
            ((struct sockaddr_in *)&listen_addr)->sin_port = ((struct sockaddr_in *)&bound)->sin_port;
        else
            ((struct sockaddr_in6 *)&listen_addr)->sin6_port = ((struct sockaddr_in6 *)&bound)->sin6_port;
        c->port = bound.ss_family == AF_INET ? ntohs(((struct sockaddr_in *)&bound)->sin_port)
                                             : ntohs(((struct sockaddr_in6 *)&bound)->sin6_port);
        r = uv_udp_bind(&c->local_udp, (const struct sockaddr *)&listen_addr, 0);
    }
    if (r == 0)
        r = uv_udp_recv_start(&c->local_udp, psgw_alloc_cb, on_local_udp_recv);
    if (r != 0) {
        c->destroying = 1;
        uv_close((uv_handle_t *)&c->listener, on_cl_handle_closed);
        uv_close((uv_handle_t *)&c->local_udp, on_cl_handle_closed);
        return r;
    }

    psgw_addr_str((struct sockaddr *)&listen_addr, a, sizeof(a));
    PSGW_INFO(TAG, "impersonating PSMoveServiceEx on %s (TCP+UDP), gateway %s, group '%s'",
              a, c->gw_str, c->group);
    *out = c;
    return 0;
}

int psgw_client_port(const psgw_client *c) { return c->port; }
unsigned psgw_client_session_count(const psgw_client *c) { return c->session_count; }

void psgw_client_destroy(psgw_client *c)
{
    if (!c || c->destroying)
        return;
    c->destroying = 1;
    while (c->sessions)
        session_close(c->sessions, "client shutting down");
    uv_close((uv_handle_t *)&c->listener, on_cl_handle_closed);
    uv_close((uv_handle_t *)&c->local_udp, on_cl_handle_closed);
}
