#ifndef PSGW_LINK_H
#define PSGW_LINK_H

/*
 * Link protocol between psmsex-client and psmsex-gateway (see docs/PROTOCOL.md).
 *
 * TCP: the client opens one TCP connection per local PSMS connection and sends HELLO.
 *      The gateway answers HELLO_ACK once its own connection to PSMS is up; after that
 *      the stream carries the unmodified PSMoveServiceEx TCP protocol.
 * UDP: datagrams are the unmodified PSMoveServiceEx UDP payloads.
 */

#include <stddef.h>
#include <stdint.h>

#define PSGW_LINK_MAGIC        "PSGW"
#define PSGW_LINK_VERSION      1u
#define PSGW_LINK_MSG_HELLO    1u
#define PSGW_LINK_MSG_HELLO_ACK 2u
#define PSGW_LINK_DEFAULT_PORT 9513
#define PSGW_PSMS_DEFAULT_PORT 9512

#define PSGW_LINK_HELLO_FIXED  10u  /* magic(4) ver(1) msg(1) token_len(2) group_len(2) */
#define PSGW_LINK_ACK_SIZE     8u   /* magic(4) ver(1) msg(1) status(1) reserved(1) */
#define PSGW_LINK_MAX_TOKEN    256u
#define PSGW_LINK_MAX_GROUP    64u

typedef enum {
    PSGW_LINK_OK                   = 0,
    PSGW_LINK_BAD_VERSION          = 1,
    PSGW_LINK_AUTH_FAILED          = 2,
    PSGW_LINK_UPSTREAM_UNAVAILABLE = 3,
    PSGW_LINK_MALFORMED            = 4
} psgw_link_status;

typedef struct {
    uint8_t version;
    char token[PSGW_LINK_MAX_TOKEN + 1];
    char group[PSGW_LINK_MAX_GROUP + 1];
} psgw_link_hello;

const char *psgw_link_status_str(psgw_link_status s);

/* Encodes HELLO into buf. Returns the number of bytes written, or 0 if it does not fit
 * or token/group exceed their limits. */
size_t psgw_link_encode_hello(uint8_t *buf, size_t cap, const char *token, const char *group);

/* Decodes HELLO from the beginning of buf.
 * Returns >0 (bytes consumed) on success, 0 if more data is needed,
 * -1 on bad magic/message, -2 on unsupported version, -3 on oversized fields. */
int psgw_link_decode_hello(const uint8_t *buf, size_t len, psgw_link_hello *out);

void psgw_link_encode_ack(uint8_t out[PSGW_LINK_ACK_SIZE], psgw_link_status status);

/* Returns >0 (bytes consumed) on success, 0 if more data is needed, -1 if malformed. */
int psgw_link_decode_ack(const uint8_t *buf, size_t len, psgw_link_status *status);

/* Compares two NUL-terminated secrets in time independent of where they differ. */
int psgw_link_token_equal(const char *a, const char *b);

#endif
