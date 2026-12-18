#include "psgw_pb.h"

int psgw_pb_read_varint(const uint8_t *buf, size_t len, size_t *pos, uint64_t *out)
{
    uint64_t value = 0;
    unsigned shift = 0;
    size_t p = *pos;

    while (p < len && shift < 64) {
        uint8_t b = buf[p++];
        value |= (uint64_t)(b & 0x7Fu) << shift;
        if ((b & 0x80u) == 0) {
            *pos = p;
            *out = value;
            return 0;
        }
        shift += 7;
    }
    return -1;
}

int psgw_pb_skip_value(const uint8_t *buf, size_t len, size_t *pos, unsigned wire_type)
{
    uint64_t tmp;

    switch (wire_type) {
    case PSGW_PB_WT_VARINT:
        return psgw_pb_read_varint(buf, len, pos, &tmp);
    case PSGW_PB_WT_I64:
        if (len - *pos < 8) return -1;
        *pos += 8;
        return 0;
    case PSGW_PB_WT_I32:
        if (len - *pos < 4) return -1;
        *pos += 4;
        return 0;
    case PSGW_PB_WT_LEN:
        if (psgw_pb_read_varint(buf, len, pos, &tmp) != 0) return -1;
        if (tmp > (uint64_t)(len - *pos)) return -1;
        *pos += (size_t)tmp;
        return 0;
    default:
        /* Groups are deprecated and never used by PSMoveProtocol.proto. */
        return -1;
    }
}

static int find_field(const uint8_t *msg, size_t len, uint32_t field, unsigned want_wt,
                      size_t *value_pos)
{
    size_t pos = 0;
    int found = 0;

    while (pos < len) {
        uint64_t key;
        uint32_t num;
        unsigned wt;

        if (psgw_pb_read_varint(msg, len, &pos, &key) != 0)
            return -1;
        num = (uint32_t)(key >> 3);
        wt = (unsigned)(key & 7u);
        if (num == 0)
            return -1;
        if (num == field && wt == want_wt) {
            *value_pos = pos;
            found = 1;
        }
        if (psgw_pb_skip_value(msg, len, &pos, wt) != 0)
            return -1;
    }
    return found;
}

int psgw_pb_find_varint(const uint8_t *msg, size_t len, uint32_t field, uint64_t *out)
{
    size_t vpos;
    int r = find_field(msg, len, field, PSGW_PB_WT_VARINT, &vpos);
    if (r != 1)
        return r;
    return psgw_pb_read_varint(msg, len, &vpos, out) == 0 ? 1 : -1;
}

int psgw_pb_find_bytes(const uint8_t *msg, size_t len, uint32_t field,
                       const uint8_t **sub, size_t *sub_len)
{
    size_t vpos;
    uint64_t n;
    int r = find_field(msg, len, field, PSGW_PB_WT_LEN, &vpos);
    if (r != 1)
        return r;
    if (psgw_pb_read_varint(msg, len, &vpos, &n) != 0 || n > (uint64_t)(len - vpos))
        return -1;
    *sub = msg + vpos;
    *sub_len = (size_t)n;
    return 1;
}

int psgw_pb_next(const uint8_t *msg, size_t len, size_t *pos, uint32_t *field, unsigned *wire_type,
                 uint64_t *varint, const uint8_t **val, size_t *val_len)
{
    uint64_t key;
    size_t start;

    if (*pos >= len)
        return 0;
    if (psgw_pb_read_varint(msg, len, pos, &key) != 0 || (key >> 3) == 0)
        return -1;
    *field = (uint32_t)(key >> 3);
    *wire_type = (unsigned)(key & 7u);
    *varint = 0;
    *val = NULL;
    *val_len = 0;
    if (*wire_type == PSGW_PB_WT_VARINT)
        return psgw_pb_read_varint(msg, len, pos, varint) == 0 ? 1 : -1;
    if (*wire_type == PSGW_PB_WT_LEN) {
        uint64_t n;
        if (psgw_pb_read_varint(msg, len, pos, &n) != 0 || n > (uint64_t)(len - *pos))
            return -1;
        *val = msg + *pos;
        *val_len = (size_t)n;
        *pos += (size_t)n;
        return 1;
    }
    start = *pos;
    if (psgw_pb_skip_value(msg, len, pos, *wire_type) != 0)
        return -1;
    *val = msg + start;
    *val_len = *pos - start;
    return 1;
}

uint32_t psgw_frame_decode_header(const uint8_t *hdr)
{
    return ((uint32_t)hdr[0] << 24) | ((uint32_t)hdr[1] << 16) |
           ((uint32_t)hdr[2] << 8) | (uint32_t)hdr[3];
}

void psgw_frame_encode_header(uint8_t *hdr, uint32_t body_len)
{
    hdr[0] = (uint8_t)(body_len >> 24);
    hdr[1] = (uint8_t)(body_len >> 16);
    hdr[2] = (uint8_t)(body_len >> 8);
    hdr[3] = (uint8_t)body_len;
}

int psgw_pb_response_connection_id(const uint8_t *body, size_t len, int32_t *conn_id)
{
    uint64_t type = 0, id = 0;
    const uint8_t *sub;
    size_t sub_len;
    int r;

    r = psgw_pb_find_varint(body, len, PSGW_PB_RESPONSE_TYPE, &type);
    if (r < 0)
        return -1;
    /* proto3: an absent enum means its default (GENERAL_RESULT = 0). */
    if (type != PSGW_PB_RESPONSE_TYPE_CONNECTION_INFO)
        return 0;

    r = psgw_pb_find_bytes(body, len, PSGW_PB_RESPONSE_CONNECTION_INFO, &sub, &sub_len);
    if (r < 0)
        return -1;
    if (r == 1) {
        r = psgw_pb_find_varint(sub, sub_len, PSGW_PB_CONNINFO_TCP_CONNECTION_ID, &id);
        if (r < 0)
            return -1;
    }
    /* Absent submessage or field: the id is 0 (the very first connection PSMS accepts). */
    *conn_id = (int32_t)(uint32_t)id;
    return 1;
}

int psgw_pb_input_frame_connection_id(const uint8_t *dgram, size_t len, int32_t *conn_id)
{
    uint32_t body_len;
    uint64_t id = 0;

    if (len < PSGW_FRAME_HEADER_SIZE)
        return -1;
    body_len = psgw_frame_decode_header(dgram);
    if (body_len > len - PSGW_FRAME_HEADER_SIZE)
        return -1;
    if (psgw_pb_find_varint(dgram + PSGW_FRAME_HEADER_SIZE, body_len,
                            PSGW_PB_INPUT_FRAME_CONNECTION_ID, &id) < 0)
        return -1;
    *conn_id = (int32_t)(uint32_t)id;
    return 0;
}
