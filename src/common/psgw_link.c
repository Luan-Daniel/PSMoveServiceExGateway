#include "psgw_link.h"

#include <string.h>

const char *psgw_link_status_str(psgw_link_status s)
{
    switch (s) {
    case PSGW_LINK_OK: return "ok";
    case PSGW_LINK_BAD_VERSION: return "unsupported link version";
    case PSGW_LINK_AUTH_FAILED: return "authentication failed";
    case PSGW_LINK_UPSTREAM_UNAVAILABLE: return "PSMoveServiceEx unavailable on gateway host";
    case PSGW_LINK_MALFORMED: return "malformed hello";
    default: return "unknown status";
    }
}

static void put_u16(uint8_t *p, size_t v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }
static size_t get_u16(const uint8_t *p) { return ((size_t)p[0] << 8) | p[1]; }

size_t psgw_link_encode_hello(uint8_t *buf, size_t cap, const char *token, const char *group)
{
    size_t tl = token ? strlen(token) : 0;
    size_t gl = group ? strlen(group) : 0;
    size_t total = PSGW_LINK_HELLO_FIXED + tl + gl;

    if (tl > PSGW_LINK_MAX_TOKEN || gl > PSGW_LINK_MAX_GROUP || total > cap)
        return 0;
    memcpy(buf, PSGW_LINK_MAGIC, 4);
    buf[4] = PSGW_LINK_VERSION;
    buf[5] = PSGW_LINK_MSG_HELLO;
    put_u16(buf + 6, tl);
    put_u16(buf + 8, gl);
    if (tl) memcpy(buf + PSGW_LINK_HELLO_FIXED, token, tl);
    if (gl) memcpy(buf + PSGW_LINK_HELLO_FIXED + tl, group, gl);
    return total;
}

int psgw_link_decode_hello(const uint8_t *buf, size_t len, psgw_link_hello *out)
{
    size_t tl, gl;
    size_t check = len < 4 ? len : 4;

    /* Reject garbage (for instance a PSMS client pointed at the gateway port) as early as possible. */
    if (memcmp(buf, PSGW_LINK_MAGIC, check) != 0)
        return -1;
    if (len >= 5 && buf[4] != PSGW_LINK_VERSION)
        return -2;
    if (len >= 6 && buf[5] != PSGW_LINK_MSG_HELLO)
        return -1;
    if (len < PSGW_LINK_HELLO_FIXED)
        return 0;

    tl = get_u16(buf + 6);
    gl = get_u16(buf + 8);
    if (tl > PSGW_LINK_MAX_TOKEN || gl > PSGW_LINK_MAX_GROUP)
        return -3;
    if (len < PSGW_LINK_HELLO_FIXED + tl + gl)
        return 0;

    out->version = buf[4];
    memcpy(out->token, buf + PSGW_LINK_HELLO_FIXED, tl);
    out->token[tl] = '\0';
    memcpy(out->group, buf + PSGW_LINK_HELLO_FIXED + tl, gl);
    out->group[gl] = '\0';
    if (strlen(out->token) != tl || strlen(out->group) != gl)
        return -1; /* embedded NUL */
    return (int)(PSGW_LINK_HELLO_FIXED + tl + gl);
}

void psgw_link_encode_ack(uint8_t out[PSGW_LINK_ACK_SIZE], psgw_link_status status)
{
    memcpy(out, PSGW_LINK_MAGIC, 4);
    out[4] = PSGW_LINK_VERSION;
    out[5] = PSGW_LINK_MSG_HELLO_ACK;
    out[6] = (uint8_t)status;
    out[7] = 0;
}

int psgw_link_decode_ack(const uint8_t *buf, size_t len, psgw_link_status *status)
{
    size_t check = len < 4 ? len : 4;

    if (memcmp(buf, PSGW_LINK_MAGIC, check) != 0)
        return -1;
    if (len < PSGW_LINK_ACK_SIZE)
        return 0;
    if (buf[5] != PSGW_LINK_MSG_HELLO_ACK)
        return -1;
    *status = (psgw_link_status)buf[6];
    return (int)PSGW_LINK_ACK_SIZE;
}

int psgw_link_token_equal(const char *a, const char *b)
{
    size_t la = strlen(a), lb = strlen(b);
    size_t n = la > lb ? la : lb;
    unsigned diff = (unsigned)(la ^ lb);
    size_t i;

    for (i = 0; i < n; i++) {
        unsigned ca = i < la ? (unsigned char)a[i] : 0u;
        unsigned cb = i < lb ? (unsigned char)b[i] : 0u;
        diff |= ca ^ cb;
    }
    return diff == 0;
}
