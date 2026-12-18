#include "psgw_framer.h"
#include "psgw_pb.h"

#include <stdlib.h>
#include <string.h>

void psgw_framer_init(psgw_framer *f, uint32_t max_body)
{
    f->buf = NULL;
    f->len = 0;
    f->cap = 0;
    f->max_body = max_body ? max_body : PSGW_FRAMER_DEFAULT_MAX_BODY;
}

void psgw_framer_free(psgw_framer *f)
{
    free(f->buf);
    f->buf = NULL;
    f->len = f->cap = 0;
}

static int reserve(psgw_framer *f, size_t need)
{
    size_t cap;
    uint8_t *nb;

    if (need <= f->cap)
        return 0;
    cap = f->cap ? f->cap : 4096;
    while (cap < need)
        cap *= 2;
    nb = (uint8_t *)realloc(f->buf, cap);
    if (!nb)
        return -1;
    f->buf = nb;
    f->cap = cap;
    return 0;
}

int psgw_framer_push(psgw_framer *f, const uint8_t *data, size_t n, psgw_frame_cb cb, void *user)
{
    size_t off = 0;

    if (n > 0) {
        if (reserve(f, f->len + n) != 0)
            return -1;
        memcpy(f->buf + f->len, data, n);
        f->len += n;
    }

    for (;;) {
        uint32_t body;
        size_t total;
        int r;

        if (f->len - off < PSGW_FRAME_HEADER_SIZE)
            break;
        body = psgw_frame_decode_header(f->buf + off);
        if (body > f->max_body) {
            f->len = 0;
            return -1;
        }
        total = PSGW_FRAME_HEADER_SIZE + (size_t)body;
        if (f->len - off < total)
            break;
        r = cb(user, f->buf + off, total);
        off += total;
        if (r != 0) {
            f->len = 0;
            return r;
        }
    }

    if (off > 0) {
        memmove(f->buf, f->buf + off, f->len - off);
        f->len -= off;
    }
    return 0;
}
