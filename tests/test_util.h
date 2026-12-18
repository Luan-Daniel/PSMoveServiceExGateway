#ifndef PSGW_TEST_UTIL_H
#define PSGW_TEST_UTIL_H

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_failures = 0;
static int g_checks = 0;

#define CHECK(cond) do { \
    g_checks++; \
    if (!(cond)) { g_failures++; fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); } \
} while (0)

#define CHECK_EQ_INT(a, b) do { \
    long long _a = (long long)(a), _b = (long long)(b); \
    g_checks++; \
    if (_a != _b) { g_failures++; fprintf(stderr, "%s:%d: CHECK_EQ failed: %s == %lld, expected %lld\n", __FILE__, __LINE__, #a, _a, _b); } \
} while (0)

#define RUN(fn) do { fprintf(stderr, "-- %s\n", #fn); fn(); } while (0)

static inline int test_summary(const char *name)
{
    fprintf(stderr, "%s: %d checks, %d failures\n", name, g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}

/* Protobuf encoding helpers for building PSMS messages in tests. */
static inline size_t put_varint(unsigned char *p, unsigned long long v)
{
    size_t n = 0;
    do {
        unsigned char b = (unsigned char)(v & 0x7F);
        v >>= 7;
        if (v) b |= 0x80;
        p[n++] = b;
    } while (v);
    return n;
}

/* Builds a framed Response{type=CONNECTION_INFO, request_id=-1, result_connection_info{tcp_connection_id=id}}
 * exactly as protobuf would (fields with default values omitted). */
static inline size_t build_conninfo_frame(unsigned char *out, int id)
{
    unsigned char body[64], sub[16];
    size_t n = 0, sl = 0;

    body[n++] = 0x08; body[n++] = 0x01;                       /* type = CONNECTION_INFO */
    body[n++] = 0x10; n += put_varint(body + n, (unsigned long long)(long long)-1); /* request_id = -1 */
    if (id != 0) { sub[sl++] = 0x08; sl += put_varint(sub + sl, (unsigned long long)(long long)id); }
    body[n++] = 0xA2; body[n++] = 0x01;                       /* field 20, wire type 2 */
    n += put_varint(body + n, sl);
    memcpy(body + n, sub, sl); n += sl;

    out[0] = (unsigned char)(n >> 24); out[1] = (unsigned char)(n >> 16);
    out[2] = (unsigned char)(n >> 8);  out[3] = (unsigned char)n;
    memcpy(out + 4, body, n);
    return n + 4;
}

/* Builds a framed DeviceInputDataFrame{connection_id=id, device_category=cat}, padded to pad bytes if pad > 0. */
static inline size_t build_input_frame(unsigned char *out, int id, int cat, size_t pad)
{
    unsigned char body[32];
    size_t n = 0, total;

    if (id != 0) { body[n++] = 0x08; n += put_varint(body + n, (unsigned long long)(long long)id); }
    if (cat != 0) { body[n++] = 0x10; n += put_varint(body + n, (unsigned long long)cat); }
    out[0] = (unsigned char)(n >> 24); out[1] = (unsigned char)(n >> 16);
    out[2] = (unsigned char)(n >> 8);  out[3] = (unsigned char)n;
    memcpy(out + 4, body, n);
    total = n + 4;
    if (pad > total) { memset(out + total, 0, pad - total); total = pad; }
    return total;
}

#endif
