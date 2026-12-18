#ifndef PSGW_PB_H
#define PSGW_PB_H

/*
 * Minimal protobuf wire-format reader.
 *
 * Phase 1 only needs to peek at two values of the PSMoveServiceEx protocol:
 *   - Response.result_connection_info.tcp_connection_id (TCP, server -> client)
 *   - DeviceInputDataFrame.connection_id               (UDP, client -> server)
 * so a full protobuf runtime is not required yet.
 */

#include <stddef.h>
#include <stdint.h>

#define PSGW_FRAME_HEADER_SIZE 4u

/* Field numbers taken from PSMoveProtocol.proto (PSMoveServiceEx 0.27.x, protocol 0.9-alpha 9.0.0). */
#define PSGW_PB_RESPONSE_TYPE               1u
#define PSGW_PB_RESPONSE_CONNECTION_INFO    20u
#define PSGW_PB_CONNINFO_TCP_CONNECTION_ID  1u
#define PSGW_PB_INPUT_FRAME_CONNECTION_ID   1u
#define PSGW_PB_RESPONSE_TYPE_CONNECTION_INFO 1u

typedef enum {
    PSGW_PB_WT_VARINT = 0,
    PSGW_PB_WT_I64    = 1,
    PSGW_PB_WT_LEN    = 2,
    PSGW_PB_WT_SGROUP = 3,
    PSGW_PB_WT_EGROUP = 4,
    PSGW_PB_WT_I32    = 5
} psgw_pb_wire_type;

/* Returns 0 on success, -1 on malformed/truncated input. */
int psgw_pb_read_varint(const uint8_t *buf, size_t len, size_t *pos, uint64_t *out);

/* Skips the value of a field whose key was just read. Returns 0 or -1. */
int psgw_pb_skip_value(const uint8_t *buf, size_t len, size_t *pos, unsigned wire_type);

/* Finds the last occurrence of a varint field (protobuf "last one wins").
 * Returns 1 if found, 0 if absent, -1 if the message is malformed. */
int psgw_pb_find_varint(const uint8_t *msg, size_t len, uint32_t field, uint64_t *out);

/* Finds the last occurrence of a length-delimited field.
 * Returns 1 if found, 0 if absent, -1 if malformed. */
int psgw_pb_find_bytes(const uint8_t *msg, size_t len, uint32_t field,
                       const uint8_t **sub, size_t *sub_len);

/* Iterates over the fields of a message. On return 1, field and wire_type describe the field;
 * varint holds a varint value; val and val_len point at other values.
 * Returns 1 for a field, 0 at the end, -1 if malformed. */
int psgw_pb_next(const uint8_t *msg, size_t len, size_t *pos, uint32_t *field, unsigned *wire_type,
                 uint64_t *varint, const uint8_t **val, size_t *val_len);

/* Decodes the 4-byte big-endian length header used by PSMoveServiceEx. */
uint32_t psgw_frame_decode_header(const uint8_t *hdr);
void psgw_frame_encode_header(uint8_t *hdr, uint32_t body_len);

/* If body is a Response of type CONNECTION_INFO, stores the connection id and returns 1.
 * Returns 0 for any other well-formed Response, -1 if malformed. */
int psgw_pb_response_connection_id(const uint8_t *body, size_t len, int32_t *conn_id);

/* Extracts connection_id from a UDP datagram carrying a framed DeviceInputDataFrame.
 * Returns 0 on success, -1 if the datagram is malformed. */
int psgw_pb_input_frame_connection_id(const uint8_t *dgram, size_t len, int32_t *conn_id);

#endif
