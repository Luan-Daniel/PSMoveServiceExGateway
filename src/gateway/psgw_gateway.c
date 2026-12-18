#include "psgw_gateway.h"
#include "psgw_framer.h"
#include "psgw_link.h"
#include "psgw_log.h"
#include "psgw_net.h"
#include "psgw_pb.h"

#include <stdlib.h>
#include <string.h>

#define TAG "gateway"
#define DEFAULT_MAX_SESSIONS 64u
#define DEFAULT_HELLO_TIMEOUT_MS 5000u
#define MAX_PENDING_BYTES (1u * 1024u * 1024u)
#define MAX_WRITE_QUEUE   (8u * 1024u * 1024u)

typedef enum { GS_HELLO, GS_CONNECTING, GS_RELAY, GS_CLOSING } gw_state;

typedef struct gw_session gw_session;

struct psgw_gateway {
    uv_loop_t *loop;
    uv_tcp_t listener;
    uv_udp_t link_udp;
    struct sockaddr_storage psms_addr;
    char token[PSGW_LINK_MAX_TOKEN + 1];
    unsigned max_sessions;
    unsigned hello_timeout_ms;
    int port;
    int open_handles;
    int destroying;
    unsigned session_count;
    unsigned next_session_id;
    gw_session *sessions;
};

struct gw_session {
    gw_session *next, *prev;
    psgw_gateway *gw;
    unsigned id;
    gw_state state;
    int open_handles;

    uv_tcp_t down;            /* from psmsex-client */
    uv_tcp_t up;              /* to PSMoveServiceEx */
    uv_connect_t up_req;
    uv_udp_t udp_up;          /* to PSMoveServiceEx, one per session so replies route back */
    uv_timer_t hello_timer;
    uv_shutdown_t shutdown_req;
    int graceful;             /* flush the HELLO_ACK before closing the client socket */
    int up_inited, udp_inited, timer_inited;

    psgw_bytes hello;
    psgw_bytes pending_up;    /* client frames received before PSMS accepted the connection */
    psgw_framer down_framer;
    psgw_framer up_framer;

    struct sockaddr_storage peer;
    char peer_str[PSGW_ADDRSTR_LEN];
    char group[PSGW_LINK_MAX_GROUP + 1];

    int has_conn_id;
    int32_t conn_id;
    int client_udp_bound;
    struct sockaddr_storage client_udp;
};

static void session_close(gw_session *s, const char *why);
static void gw_maybe_free(psgw_gateway *gw);

/* ---------- session lifetime ---------- */

static void on_session_handle_closed(uv_handle_t *h)
{
    gw_session *s = (gw_session *)h->data;
    if (--s->open_handles == 0) {
        psgw_gateway *gw = s->gw;
        psgw_bytes_free(&s->hello);
        psgw_bytes_free(&s->pending_up);
        psgw_framer_free(&s->down_framer);
        psgw_framer_free(&s->up_framer);
        free(s);
        gw->session_count--;
        gw_maybe_free(gw);
    }
}

static void close_handle(gw_session *s, uv_handle_t *h)
{
    if (!uv_is_closing(h))
        uv_close(h, on_session_handle_closed);
}

static void on_down_shutdown(uv_shutdown_t *req, int status)
{
    gw_session *s = (gw_session *)req->data;
    (void)status;
    close_handle(s, (uv_handle_t *)&s->down);
}

static void session_close(gw_session *s, const char *why)
{
    psgw_gateway *gw = s->gw;

    if (s->state == GS_CLOSING)
        return;
    s->state = GS_CLOSING;

    if (s->has_conn_id)
        PSGW_INFO(TAG, "session %u (%s, group '%s', psms id %d) closed: %s",
                  s->id, s->peer_str, s->group, (int)s->conn_id, why);
    else
        PSGW_INFO(TAG, "session %u (%s) closed: %s", s->id, s->peer_str, why);

    if (s->prev) s->prev->next = s->next; else gw->sessions = s->next;
    if (s->next) s->next->prev = s->prev;
    s->next = s->prev = NULL;

    s->shutdown_req.data = s;
    if (!s->graceful || gw->destroying ||
        uv_shutdown(&s->shutdown_req, (uv_stream_t *)&s->down, on_down_shutdown) != 0)
        close_handle(s, (uv_handle_t *)&s->down);
    if (s->up_inited) close_handle(s, (uv_handle_t *)&s->up);
    if (s->udp_inited) close_handle(s, (uv_handle_t *)&s->udp_up);
    if (s->timer_inited) close_handle(s, (uv_handle_t *)&s->hello_timer);
}

static void send_ack_and_close(gw_session *s, psgw_link_status st)
{
    uint8_t ack[PSGW_LINK_ACK_SIZE];
    psgw_link_encode_ack(ack, st);
    if (psgw_write_copy((uv_stream_t *)&s->down, ack, sizeof(ack)) == 0)
        s->graceful = 1;
    session_close(s, psgw_link_status_str(st));
}

static int stream_write(gw_session *s, uv_stream_t *st, const uint8_t *data, size_t len)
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

/* ---------- PSMS -> client (TCP) ---------- */

static int on_up_frame(void *user, const uint8_t *frame, size_t len)
{
    gw_session *s = (gw_session *)user;

    if (!s->has_conn_id) {
        int32_t id;
        int r = psgw_pb_response_connection_id(frame + PSGW_FRAME_HEADER_SIZE,
                                               len - PSGW_FRAME_HEADER_SIZE, &id);
        if (r == 1) {
            s->has_conn_id = 1;
            s->conn_id = id;
            PSGW_INFO(TAG, "session %u: PSMS assigned connection id %d", s->id, (int)id);
        } else if (r < 0) {
            PSGW_WARN(TAG, "session %u: could not parse a PSMS response", s->id);
        }
    }
    return stream_write(s, (uv_stream_t *)&s->down, frame, len) == 0 ? 0 : 1;
}

static void on_up_read(uv_stream_t *st, ssize_t nread, const uv_buf_t *buf)
{
    gw_session *s = (gw_session *)st->data;

    if (nread > 0 && s->state == GS_RELAY) {
        int r = psgw_framer_push(&s->up_framer, (const uint8_t *)buf->base, (size_t)nread, on_up_frame, s);
        if (r < 0)
            session_close(s, "invalid frame from PSMS");
    } else if (nread < 0) {
        session_close(s, nread == UV_EOF ? "PSMS closed the connection" : uv_strerror((int)nread));
    }
    free(buf->base);
}

/* ---------- client -> PSMS (TCP) ---------- */

static int on_down_frame(void *user, const uint8_t *frame, size_t len)
{
    gw_session *s = (gw_session *)user;

    if (s->state == GS_RELAY)
        return stream_write(s, (uv_stream_t *)&s->up, frame, len) == 0 ? 0 : 1;

    if (s->pending_up.len + len > MAX_PENDING_BYTES || psgw_bytes_append(&s->pending_up, frame, len) != 0) {
        session_close(s, "too much data before PSMS was ready");
        return 1;
    }
    return 0;
}

/* ---------- PSMS connection ---------- */

static void on_udp_up_recv(uv_udp_t *h, ssize_t nread, const uv_buf_t *buf,
                           const struct sockaddr *addr, unsigned flags)
{
    gw_session *s = (gw_session *)h->data;

    if (nread > 0 && addr && s->state == GS_RELAY && s->client_udp_bound) {
        if ((flags & UV_UDP_PARTIAL) == 0)
            psgw_udp_send_copy(&s->gw->link_udp, buf->base, (size_t)nread,
                               (const struct sockaddr *)&s->client_udp);
    }
    free(buf->base);
}

static void on_up_connected(uv_connect_t *req, int status)
{
    gw_session *s = (gw_session *)req->data;
    psgw_gateway *gw = s->gw;
    struct sockaddr_storage bind_addr;
    uint8_t ack[PSGW_LINK_ACK_SIZE];

    if (s->state == GS_CLOSING)
        return;
    if (status != 0) {
        PSGW_WARN(TAG, "session %u: cannot reach PSMoveServiceEx: %s", s->id, uv_strerror(status));
        send_ack_and_close(s, PSGW_LINK_UPSTREAM_UNAVAILABLE);
        return;
    }

    memset(&bind_addr, 0, sizeof(bind_addr));
    if (gw->psms_addr.ss_family == AF_INET6) {
        uv_ip6_addr("::", 0, (struct sockaddr_in6 *)&bind_addr);
    } else {
        uv_ip4_addr("0.0.0.0", 0, (struct sockaddr_in *)&bind_addr);
    }
    if (uv_udp_init(gw->loop, &s->udp_up) != 0) {
        send_ack_and_close(s, PSGW_LINK_UPSTREAM_UNAVAILABLE);
        return;
    }
    s->udp_up.data = s;
    s->udp_inited = 1;
    s->open_handles++;
    if (uv_udp_bind(&s->udp_up, (const struct sockaddr *)&bind_addr, 0) != 0 ||
        uv_udp_recv_start(&s->udp_up, psgw_alloc_cb, on_udp_up_recv) != 0 ||
        uv_read_start((uv_stream_t *)&s->up, psgw_alloc_cb, on_up_read) != 0) {
        send_ack_and_close(s, PSGW_LINK_UPSTREAM_UNAVAILABLE);
        return;
    }
    uv_tcp_nodelay(&s->up, 1);

    s->state = GS_RELAY;
    psgw_link_encode_ack(ack, PSGW_LINK_OK);
    if (stream_write(s, (uv_stream_t *)&s->down, ack, sizeof(ack)) != 0)
        return;
    if (s->pending_up.len) {
        if (stream_write(s, (uv_stream_t *)&s->up, s->pending_up.data, s->pending_up.len) != 0)
            return;
        psgw_bytes_free(&s->pending_up);
    }
    PSGW_INFO(TAG, "session %u (%s, group '%s'): relaying to PSMoveServiceEx", s->id, s->peer_str, s->group);
}

static void start_upstream(gw_session *s)
{
    psgw_gateway *gw = s->gw;
    int r;

    if (s->timer_inited)
        uv_timer_stop(&s->hello_timer);

    r = uv_tcp_init(gw->loop, &s->up);
    if (r != 0) {
        send_ack_and_close(s, PSGW_LINK_UPSTREAM_UNAVAILABLE);
        return;
    }
    s->up.data = s;
    s->up_inited = 1;
    s->open_handles++;
    s->up_req.data = s;
    s->state = GS_CONNECTING;
    r = uv_tcp_connect(&s->up_req, &s->up, (const struct sockaddr *)&gw->psms_addr, on_up_connected);
    if (r != 0) {
        PSGW_WARN(TAG, "session %u: connect to PSMoveServiceEx failed: %s", s->id, uv_strerror(r));
        send_ack_and_close(s, PSGW_LINK_UPSTREAM_UNAVAILABLE);
    }
}

/* ---------- client connection ---------- */

static void handle_hello(gw_session *s)
{
    psgw_link_hello hello;
    int r = psgw_link_decode_hello(s->hello.data, s->hello.len, &hello);

    if (r == 0)
        return; /* need more bytes */
    if (r == -2) {
        send_ack_and_close(s, PSGW_LINK_BAD_VERSION);
        return;
    }
    if (r < 0) {
        /* Not a psmsex-client; answer anyway so a human pointing a PSMS client here sees why. */
        send_ack_and_close(s, PSGW_LINK_MALFORMED);
        return;
    }
    if (s->gw->token[0] && !psgw_link_token_equal(s->gw->token, hello.token)) {
        PSGW_WARN(TAG, "session %u (%s): wrong token", s->id, s->peer_str);
        send_ack_and_close(s, PSGW_LINK_AUTH_FAILED);
        return;
    }
    memcpy(s->group, hello.group, sizeof(s->group));
    PSGW_INFO(TAG, "session %u (%s): hello ok, group '%s'", s->id, s->peer_str, s->group);

    {
        size_t consumed = (size_t)r;
        size_t rest = s->hello.len - consumed;
        const uint8_t *extra = s->hello.data + consumed;
        start_upstream(s);
        if (s->state != GS_CLOSING && rest > 0 &&
            psgw_framer_push(&s->down_framer, extra, rest, on_down_frame, s) < 0)
            session_close(s, "invalid frame from client");
    }
    psgw_bytes_free(&s->hello);
}

static void on_down_read(uv_stream_t *st, ssize_t nread, const uv_buf_t *buf)
{
    gw_session *s = (gw_session *)st->data;

    if (nread > 0) {
        if (s->state == GS_HELLO) {
            if (psgw_bytes_append(&s->hello, buf->base, (size_t)nread) != 0)
                session_close(s, "out of memory");
            else
                handle_hello(s);
        } else if (s->state == GS_CONNECTING || s->state == GS_RELAY) {
            if (psgw_framer_push(&s->down_framer, (const uint8_t *)buf->base, (size_t)nread, on_down_frame, s) < 0)
                session_close(s, "invalid frame from client");
        }
    } else if (nread < 0) {
        session_close(s, nread == UV_EOF ? "client disconnected" : uv_strerror((int)nread));
    }
    free(buf->base);
}

static void on_hello_timeout(uv_timer_t *t)
{
    gw_session *s = (gw_session *)t->data;
    if (s->state == GS_HELLO)
        session_close(s, "no hello received in time");
}

static void on_new_client(uv_stream_t *server, int status)
{
    psgw_gateway *gw = (psgw_gateway *)server->data;
    gw_session *s;
    int namelen = (int)sizeof(struct sockaddr_storage);

    if (status != 0) {
        PSGW_WARN(TAG, "accept error: %s", uv_strerror(status));
        return;
    }
    s = (gw_session *)calloc(1, sizeof(*s));
    if (!s)
        return;
    s->gw = gw;
    s->id = ++gw->next_session_id;
    s->state = GS_HELLO;
    psgw_framer_init(&s->down_framer, 0);
    psgw_framer_init(&s->up_framer, 0);

    uv_tcp_init(gw->loop, &s->down);
    s->down.data = s;
    s->open_handles = 1;
    gw->session_count++;

    if (uv_accept(server, (uv_stream_t *)&s->down) != 0) {
        strcpy(s->peer_str, "?");
        session_close(s, "accept failed");
        return;
    }
    uv_tcp_getpeername(&s->down, (struct sockaddr *)&s->peer, &namelen);
    psgw_addr_str((struct sockaddr *)&s->peer, s->peer_str, sizeof(s->peer_str));
    uv_tcp_nodelay(&s->down, 1);

    s->next = gw->sessions;
    if (gw->sessions) gw->sessions->prev = s;
    gw->sessions = s;

    if (gw->session_count > gw->max_sessions) {
        PSGW_WARN(TAG, "rejecting %s: session limit (%u) reached", s->peer_str, gw->max_sessions);
        session_close(s, "session limit reached");
        return;
    }

    PSGW_INFO(TAG, "session %u: connection from %s", s->id, s->peer_str);

    uv_timer_init(gw->loop, &s->hello_timer);
    s->hello_timer.data = s;
    s->timer_inited = 1;
    s->open_handles++;
    uv_timer_start(&s->hello_timer, on_hello_timeout, gw->hello_timeout_ms, 0);

    if (uv_read_start((uv_stream_t *)&s->down, psgw_alloc_cb, on_down_read) != 0)
        session_close(s, "read failed");
}

/* ---------- client -> PSMS (UDP) ---------- */

static void on_link_udp_recv(uv_udp_t *h, ssize_t nread, const uv_buf_t *buf,
                             const struct sockaddr *addr, unsigned flags)
{
    psgw_gateway *gw = (psgw_gateway *)h->data;
    gw_session *s;
    int32_t conn_id;

    if (nread <= 0 || !addr || (flags & UV_UDP_PARTIAL))
        goto done;
    if (psgw_pb_input_frame_connection_id((const uint8_t *)buf->base, (size_t)nread, &conn_id) != 0) {
        PSGW_DEBUG(TAG, "dropping malformed datagram");
        goto done;
    }
    for (s = gw->sessions; s; s = s->next) {
        if (s->state == GS_RELAY && s->has_conn_id && s->conn_id == conn_id)
            break;
    }
    if (!s) {
        PSGW_DEBUG(TAG, "dropping datagram for unknown connection id %d", (int)conn_id);
        goto done;
    }
    /* A datagram is only accepted from the host that owns the TCP session. */
    if (!psgw_same_ip(addr, (const struct sockaddr *)&s->peer)) {
        char from[PSGW_ADDRSTR_LEN];
        psgw_addr_str(addr, from, sizeof(from));
        PSGW_WARN(TAG, "dropping datagram for id %d from %s (session belongs to %s)",
                  (int)conn_id, from, s->peer_str);
        goto done;
    }
    if (!s->client_udp_bound || !psgw_same_endpoint(addr, (const struct sockaddr *)&s->client_udp)) {
        char from[PSGW_ADDRSTR_LEN];
        memcpy(&s->client_udp, addr, psgw_addr_len(addr));
        s->client_udp_bound = 1;
        psgw_addr_str(addr, from, sizeof(from));
        PSGW_INFO(TAG, "session %u: UDP bound to %s", s->id, from);
    }
    psgw_udp_send_copy(&s->udp_up, buf->base, (size_t)nread, (const struct sockaddr *)&gw->psms_addr);

done:
    free(buf->base);
}

/* ---------- gateway lifetime ---------- */

static void gw_maybe_free(psgw_gateway *gw)
{
    if (gw->destroying && gw->open_handles == 0 && gw->session_count == 0)
        free(gw);
}

static void on_gw_handle_closed(uv_handle_t *h)
{
    psgw_gateway *gw = (psgw_gateway *)h->data;
    gw->open_handles--;
    gw_maybe_free(gw);
}

int psgw_gateway_create(uv_loop_t *loop, const psgw_gateway_config *cfg, psgw_gateway **out)
{
    psgw_gateway *gw;
    struct sockaddr_storage listen_addr, bound = { 0 };
    int namelen = (int)sizeof(bound);
    char a[PSGW_ADDRSTR_LEN], b[PSGW_ADDRSTR_LEN];
    int r;

    *out = NULL;
    gw = (psgw_gateway *)calloc(1, sizeof(*gw));
    if (!gw)
        return UV_ENOMEM;
    gw->loop = loop;
    gw->max_sessions = cfg->max_sessions ? cfg->max_sessions : DEFAULT_MAX_SESSIONS;
    gw->hello_timeout_ms = cfg->hello_timeout_ms ? cfg->hello_timeout_ms : DEFAULT_HELLO_TIMEOUT_MS;
    if (cfg->token) {
        if (strlen(cfg->token) > PSGW_LINK_MAX_TOKEN) {
            free(gw);
            return UV_EINVAL;
        }
        strcpy(gw->token, cfg->token);
    }

    r = psgw_resolve(loop, cfg->listen ? cfg->listen : "0.0.0.0", PSGW_LINK_DEFAULT_PORT, &listen_addr);
    if (r == 0)
        r = psgw_resolve(loop, cfg->psms ? cfg->psms : "127.0.0.1", PSGW_PSMS_DEFAULT_PORT, &gw->psms_addr);
    if (r != 0) {
        free(gw);
        return r;
    }

    uv_tcp_init(loop, &gw->listener);
    gw->listener.data = gw;
    gw->open_handles++;
    uv_udp_init(loop, &gw->link_udp);
    gw->link_udp.data = gw;
    gw->open_handles++;

    r = uv_tcp_bind(&gw->listener, (const struct sockaddr *)&listen_addr, 0);
    if (r == 0)
        r = uv_listen((uv_stream_t *)&gw->listener, 16, on_new_client);
    if (r == 0)
        r = uv_tcp_getsockname(&gw->listener, (struct sockaddr *)&bound, &namelen);
    if (r == 0) {
        /* UDP uses the same port as TCP, which matters when port 0 was requested. */
        if (bound.ss_family == AF_INET)
            ((struct sockaddr_in *)&listen_addr)->sin_port = ((struct sockaddr_in *)&bound)->sin_port;
        else
            ((struct sockaddr_in6 *)&listen_addr)->sin6_port = ((struct sockaddr_in6 *)&bound)->sin6_port;
        gw->port = bound.ss_family == AF_INET ? ntohs(((struct sockaddr_in *)&bound)->sin_port)
                                              : ntohs(((struct sockaddr_in6 *)&bound)->sin6_port);
        r = uv_udp_bind(&gw->link_udp, (const struct sockaddr *)&listen_addr, 0);
    }
    if (r == 0)
        r = uv_udp_recv_start(&gw->link_udp, psgw_alloc_cb, on_link_udp_recv);
    if (r != 0) {
        gw->destroying = 1;
        uv_close((uv_handle_t *)&gw->listener, on_gw_handle_closed);
        uv_close((uv_handle_t *)&gw->link_udp, on_gw_handle_closed);
        return r;
    }

    psgw_addr_str((struct sockaddr *)&listen_addr, a, sizeof(a));
    psgw_addr_str((struct sockaddr *)&gw->psms_addr, b, sizeof(b));
    PSGW_INFO(TAG, "listening on %s (TCP+UDP), PSMoveServiceEx at %s, auth %s",
              a, b, gw->token[0] ? "on" : "OFF");
    *out = gw;
    return 0;
}

int psgw_gateway_port(const psgw_gateway *gw) { return gw->port; }
unsigned psgw_gateway_session_count(const psgw_gateway *gw) { return gw->session_count; }

void psgw_gateway_destroy(psgw_gateway *gw)
{
    if (!gw || gw->destroying)
        return;
    gw->destroying = 1;
    while (gw->sessions)
        session_close(gw->sessions, "gateway shutting down");
    uv_close((uv_handle_t *)&gw->listener, on_gw_handle_closed);
    uv_close((uv_handle_t *)&gw->link_udp, on_gw_handle_closed);
}
