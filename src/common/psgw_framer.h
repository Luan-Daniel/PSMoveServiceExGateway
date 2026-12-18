#ifndef PSGW_FRAMER_H
#define PSGW_FRAMER_H

/*
 * Reassembles the PSMoveServiceEx TCP stream into whole frames
 * (4-byte big-endian length followed by a protobuf body).
 */

#include <stddef.h>
#include <stdint.h>

#define PSGW_FRAMER_DEFAULT_MAX_BODY (16u * 1024u * 1024u)

/* Called once per complete frame. `frame` includes the 4-byte header.
 * Return 0 to continue, non-zero to abort (the value is returned by push). */
typedef int (*psgw_frame_cb)(void *user, const uint8_t *frame, size_t frame_len);

typedef struct {
    uint8_t *buf;
    size_t len;
    size_t cap;
    uint32_t max_body;
} psgw_framer;

void psgw_framer_init(psgw_framer *f, uint32_t max_body);
void psgw_framer_free(psgw_framer *f);

/* Feeds bytes. Returns 0 on success, -1 on an oversized frame or out of memory,
 * or the non-zero value returned by the callback. */
int psgw_framer_push(psgw_framer *f, const uint8_t *data, size_t n, psgw_frame_cb cb, void *user);

#endif
