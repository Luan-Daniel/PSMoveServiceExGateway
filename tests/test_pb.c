#include "psgw_pb.h"
#include "test_util.h"

static void test_varint(void)
{
    const unsigned char a[] = { 0xAC, 0x02 };
    const unsigned char trunc[] = { 0x80, 0x80 };
    unsigned char buf[16];
    unsigned long long v;
    size_t pos = 0, n;
    uint64_t out;

    CHECK_EQ_INT(psgw_pb_read_varint(a, sizeof(a), &pos, &out), 0);
    CHECK_EQ_INT(out, 300);
    CHECK_EQ_INT(pos, 2);

    pos = 0;
    CHECK_EQ_INT(psgw_pb_read_varint(trunc, sizeof(trunc), &pos, &out), -1);

    v = (unsigned long long)(long long)-1;
    n = put_varint(buf, v);
    CHECK_EQ_INT(n, 10);
    pos = 0;
    CHECK_EQ_INT(psgw_pb_read_varint(buf, n, &pos, &out), 0);
    CHECK_EQ_INT((int32_t)(uint32_t)out, -1);
}

static void test_find(void)
{
    /* field1 varint 7, field2 len "ab", field3 fixed32, field1 varint 9 (last wins) */
    const unsigned char m[] = { 0x08, 0x07, 0x12, 0x02, 'a', 'b', 0x1D, 1, 2, 3, 4, 0x08, 0x09 };
    const unsigned char bad[] = { 0x12, 0x05, 'a' };
    const uint8_t *sub;
    size_t sl;
    uint64_t v;

    CHECK_EQ_INT(psgw_pb_find_varint(m, sizeof(m), 1, &v), 1);
    CHECK_EQ_INT(v, 9);
    CHECK_EQ_INT(psgw_pb_find_bytes(m, sizeof(m), 2, &sub, &sl), 1);
    CHECK_EQ_INT(sl, 2);
    CHECK(memcmp(sub, "ab", 2) == 0);
    CHECK_EQ_INT(psgw_pb_find_varint(m, sizeof(m), 4, &v), 0);
    CHECK_EQ_INT(psgw_pb_find_varint(bad, sizeof(bad), 1, &v), -1);
    CHECK_EQ_INT(psgw_pb_find_varint(m, 0, 1, &v), 0);
}

static void test_conninfo(void)
{
    unsigned char f[64];
    int ids[] = { 0, 1, 7, 300, 2147483647 };
    size_t i;

    for (i = 0; i < sizeof(ids) / sizeof(ids[0]); i++) {
        int32_t got = -99;
        size_t n = build_conninfo_frame(f, ids[i]);
        CHECK_EQ_INT(psgw_frame_decode_header(f), n - 4);
        CHECK_EQ_INT(psgw_pb_response_connection_id(f + 4, n - 4, &got), 1);
        CHECK_EQ_INT(got, ids[i]);
    }

    {
        /* A GENERAL_RESULT response (type omitted) is not connection info. */
        const unsigned char general[] = { 0x10, 0x05, 0x18, 0x00 };
        int32_t got;
        CHECK_EQ_INT(psgw_pb_response_connection_id(general, sizeof(general), &got), 0);
        CHECK_EQ_INT(psgw_pb_response_connection_id(general, 0, &got), 0);
    }
    {
        const unsigned char broken[] = { 0x08, 0x01, 0xA2, 0x01, 0x09 };
        int32_t got;
        CHECK_EQ_INT(psgw_pb_response_connection_id(broken, sizeof(broken), &got), -1);
    }
}

static void test_input_frame(void)
{
    unsigned char d[600];
    int32_t id = -1;
    size_t n;

    n = build_input_frame(d, 0, 0, 0);
    CHECK_EQ_INT(psgw_pb_input_frame_connection_id(d, n, &id), 0);
    CHECK_EQ_INT(id, 0);

    n = build_input_frame(d, 42, 1, 68); /* padded like the real client */
    CHECK_EQ_INT(psgw_pb_input_frame_connection_id(d, n, &id), 0);
    CHECK_EQ_INT(id, 42);

    CHECK_EQ_INT(psgw_pb_input_frame_connection_id(d, 3, &id), -1);
    d[3] = 200; /* claims more bytes than present */
    CHECK_EQ_INT(psgw_pb_input_frame_connection_id(d, 10, &id), -1);
}

static void test_header(void)
{
    unsigned char h[4];
    psgw_frame_encode_header(h, 0x01020304u);
    CHECK(h[0] == 1 && h[1] == 2 && h[2] == 3 && h[3] == 4);
    CHECK_EQ_INT(psgw_frame_decode_header(h), 0x01020304u);
}

int main(void)
{
    RUN(test_varint);
    RUN(test_find);
    RUN(test_conninfo);
    RUN(test_input_frame);
    RUN(test_header);
    return test_summary("test_pb");
}
