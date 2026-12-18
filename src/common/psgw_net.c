#include "psgw_net.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int psgw_resolve(uv_loop_t *loop, const char *spec, int default_port, struct sockaddr_storage *out)
{
    char host[256];
    char port[16];
    const char *colon;
    uv_getaddrinfo_t req;
    struct addrinfo hints;
    int r;

    if (!spec || !*spec)
        return UV_EINVAL;

    if (spec[0] == '[') {
        const char *end = strchr(spec, ']');
        size_t hl;
        if (!end)
            return UV_EINVAL;
        hl = (size_t)(end - spec - 1);
        if (hl >= sizeof(host))
            return UV_EINVAL;
        memcpy(host, spec + 1, hl);
        host[hl] = '\0';
        if (end[1] == ':')
            snprintf(port, sizeof(port), "%s", end + 2);
        else if (end[1] == '\0')
            snprintf(port, sizeof(port), "%d", default_port);
        else
            return UV_EINVAL;
    } else {
        colon = strrchr(spec, ':');
        if (colon && strchr(spec, ':') == colon) {
            size_t hl = (size_t)(colon - spec);
            if (hl >= sizeof(host))
                return UV_EINVAL;
            memcpy(host, spec, hl);
            host[hl] = '\0';
            snprintf(port, sizeof(port), "%s", colon + 1);
        } else {
            /* No port, or a bare IPv6 address. */
            if (strlen(spec) >= sizeof(host))
                return UV_EINVAL;
            snprintf(host, sizeof(host), "%s", spec);
            snprintf(port, sizeof(port), "%d", default_port);
        }
    }

    {
        char *endp;
        long pn = strtol(port, &endp, 10);
        if (*port == '\0' || *endp != '\0' || pn < 0 || pn > 65535)
            return UV_EINVAL;
    }

    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    r = uv_getaddrinfo(loop, &req, NULL, host[0] ? host : "0.0.0.0", port, &hints);
    if (r != 0)
        return r;
    memset(out, 0, sizeof(*out));
    memcpy(out, req.addrinfo->ai_addr, req.addrinfo->ai_addrlen);
    uv_freeaddrinfo(req.addrinfo);
    return 0;
}

void psgw_addr_str(const struct sockaddr *sa, char *buf, size_t len)
{
    char ip[64] = "?";
    int port = 0;

    if (sa->sa_family == AF_INET) {
        const struct sockaddr_in *s4 = (const struct sockaddr_in *)sa;
        uv_ip4_name(s4, ip, sizeof(ip));
        port = ntohs(s4->sin_port);
        snprintf(buf, len, "%s:%d", ip, port);
    } else if (sa->sa_family == AF_INET6) {
        const struct sockaddr_in6 *s6 = (const struct sockaddr_in6 *)sa;
        uv_ip6_name(s6, ip, sizeof(ip));
        port = ntohs(s6->sin6_port);
        snprintf(buf, len, "[%s]:%d", ip, port);
    } else {
        snprintf(buf, len, "<unknown>");
    }
}

static int ip_bytes(const struct sockaddr *sa, uint8_t out[16])
{
    static const uint8_t mapped[12] = { 0,0,0,0,0,0,0,0,0,0,0xff,0xff };

    if (sa->sa_family == AF_INET) {
        memcpy(out, mapped, 12);
        memcpy(out + 12, &((const struct sockaddr_in *)sa)->sin_addr, 4);
        return 0;
    }
    if (sa->sa_family == AF_INET6) {
        memcpy(out, &((const struct sockaddr_in6 *)sa)->sin6_addr, 16);
        return 0;
    }
    return -1;
}

static int addr_port(const struct sockaddr *sa)
{
    if (sa->sa_family == AF_INET)
        return ntohs(((const struct sockaddr_in *)sa)->sin_port);
    if (sa->sa_family == AF_INET6)
        return ntohs(((const struct sockaddr_in6 *)sa)->sin6_port);
    return -1;
}

int psgw_same_ip(const struct sockaddr *a, const struct sockaddr *b)
{
    uint8_t x[16], y[16];
    if (ip_bytes(a, x) != 0 || ip_bytes(b, y) != 0)
        return 0;
    return memcmp(x, y, 16) == 0;
}

int psgw_same_endpoint(const struct sockaddr *a, const struct sockaddr *b)
{
    return psgw_same_ip(a, b) && addr_port(a) == addr_port(b);
}

socklen_t psgw_addr_len(const struct sockaddr *sa)
{
    return sa->sa_family == AF_INET6 ? (socklen_t)sizeof(struct sockaddr_in6)
                                     : (socklen_t)sizeof(struct sockaddr_in);
}

typedef struct {
    uv_write_t req;
    uv_buf_t buf;
} write_req_t;

static void on_write_done(uv_write_t *req, int status)
{
    write_req_t *w = (write_req_t *)req;
    (void)status; /* Errors surface as a read error/EOF on the same stream. */
    free(w);
}

int psgw_write_copy(uv_stream_t *stream, const void *data, size_t len)
{
    write_req_t *w;
    int r;

    if (len == 0)
        return 0;
    w = (write_req_t *)malloc(sizeof(*w) + len);
    if (!w)
        return UV_ENOMEM;
    w->buf = uv_buf_init((char *)(w + 1), (unsigned)len);
    memcpy(w->buf.base, data, len);
    r = uv_write(&w->req, stream, &w->buf, 1, on_write_done);
    if (r != 0)
        free(w);
    return r;
}

void psgw_alloc_cb(uv_handle_t *handle, size_t suggested, uv_buf_t *buf)
{
    (void)handle;
    if (suggested < 2048)
        suggested = 2048;
    buf->base = (char *)malloc(suggested);
    buf->len = buf->base ? (unsigned)suggested : 0;
}

typedef struct {
    uv_udp_send_t req;
    uv_buf_t buf;
} udp_req_t;

static void on_udp_send_done(uv_udp_send_t *req, int status)
{
    (void)status; /* UDP is best effort, exactly like PSMoveServiceEx itself. */
    free(req);
}

int psgw_udp_send_copy(uv_udp_t *udp, const void *data, size_t len, const struct sockaddr *to)
{
    udp_req_t *u;
    int r;

    u = (udp_req_t *)malloc(sizeof(*u) + len);
    if (!u)
        return UV_ENOMEM;
    u->buf = uv_buf_init((char *)(u + 1), (unsigned)len);
    if (len)
        memcpy(u->buf.base, data, len);
    r = uv_udp_send(&u->req, udp, &u->buf, 1, to, on_udp_send_done);
    if (r != 0)
        free(u);
    return r;
}

int psgw_bytes_append(psgw_bytes *b, const void *data, size_t n)
{
    if (b->len + n > b->cap) {
        size_t cap = b->cap ? b->cap : 1024;
        uint8_t *nd;
        while (cap < b->len + n)
            cap *= 2;
        nd = (uint8_t *)realloc(b->data, cap);
        if (!nd)
            return -1;
        b->data = nd;
        b->cap = cap;
    }
    if (n)
        memcpy(b->data + b->len, data, n);
    b->len += n;
    return 0;
}

void psgw_bytes_consume(psgw_bytes *b, size_t n)
{
    if (n >= b->len) {
        b->len = 0;
        return;
    }
    memmove(b->data, b->data + n, b->len - n);
    b->len -= n;
}

void psgw_bytes_free(psgw_bytes *b)
{
    free(b->data);
    b->data = NULL;
    b->len = b->cap = 0;
}
