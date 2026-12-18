#ifndef PSGW_NET_H
#define PSGW_NET_H

#include <uv.h>
#include <stddef.h>
#include <stdint.h>

#define PSGW_ADDRSTR_LEN 64

/* Resolves "host:port", "[v6addr]:port" or "host" (with default_port) synchronously.
 * Returns 0 or a libuv error code. */
int psgw_resolve(uv_loop_t *loop, const char *spec, int default_port, struct sockaddr_storage *out);

/* Formats an address as "ip:port". Always NUL-terminates. */
void psgw_addr_str(const struct sockaddr *sa, char *buf, size_t len);

/* 1 if both addresses carry the same IP (port ignored; IPv4-mapped IPv6 equals IPv4). */
int psgw_same_ip(const struct sockaddr *a, const struct sockaddr *b);

/* 1 if both addresses carry the same IP and port. */
int psgw_same_endpoint(const struct sockaddr *a, const struct sockaddr *b);

socklen_t psgw_addr_len(const struct sockaddr *sa);

/* Copies data and queues a write on stream. Returns 0 or a libuv error code. */
int psgw_write_copy(uv_stream_t *stream, const void *data, size_t len);

/* Copies data and queues a datagram. Returns 0 or a libuv error code. */
int psgw_udp_send_copy(uv_udp_t *udp, const void *data, size_t len, const struct sockaddr *to);

/* Growable byte buffer. */
typedef struct {
    uint8_t *data;
    size_t len;
    size_t cap;
} psgw_bytes;

int psgw_bytes_append(psgw_bytes *b, const void *data, size_t n);
void psgw_bytes_consume(psgw_bytes *b, size_t n);
void psgw_bytes_free(psgw_bytes *b);

/* Allocator for uv_read_start / uv_udp_recv_start using malloc. Free buf->base in the read cb. */
void psgw_alloc_cb(uv_handle_t *handle, size_t suggested, uv_buf_t *buf);

#endif
