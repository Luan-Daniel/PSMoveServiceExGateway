#include "psgw_framer.h"
#include "test_util.h"

typedef struct {
    int count;
    size_t lens[16];
    unsigned char last[64];
    int stop_after;
} sink;

static int collect(void *user, const uint8_t *frame, size_t len)
{
    sink *s = (sink *)user;
    if (s->count < 16) s->lens[s->count] = len;
    if (len <= sizeof(s->last)) memcpy(s->last, frame, len);
    s->count++;
    return (s->stop_after && s->count >= s->stop_after) ? 7 : 0;
}

static size_t make(unsigned char *p, const char *body)
{
    size_t n = strlen(body);
    p[0] = 0; p[1] = 0; p[2] = (unsigned char)(n >> 8); p[3] = (unsigned char)n;
    memcpy(p + 4, body, n);
    return n + 4;
}

static void test_byte_by_byte(void)
{
    psgw_framer f;
    sink s = { 0 };
    unsigned char buf[64];
    size_t n = make(buf, "hello"), i;

    psgw_framer_init(&f, 0);
    for (i = 0; i < n; i++)
        CHECK_EQ_INT(psgw_framer_push(&f, buf + i, 1, collect, &s), 0);
    CHECK_EQ_INT(s.count, 1);
    CHECK_EQ_INT(s.lens[0], 9);
    CHECK(memcmp(s.last + 4, "hello", 5) == 0);
    psgw_framer_free(&f);
}

static void test_many_in_one(void)
{
    psgw_framer f;
    sink s = { 0 };
    unsigned char buf[128];
    size_t n = 0;

    n += make(buf + n, "a");
    n += make(buf + n, "");
    n += make(buf + n, "ccc");
    buf[n++] = 0; buf[n++] = 0; /* half a header */

    psgw_framer_init(&f, 0);
    CHECK_EQ_INT(psgw_framer_push(&f, buf, n, collect, &s), 0);
    CHECK_EQ_INT(s.count, 3);
    CHECK_EQ_INT(s.lens[1], 4);
    CHECK_EQ_INT(f.len, 2);
    {
        unsigned char rest[] = { 0, 1, 'z' };
        CHECK_EQ_INT(psgw_framer_push(&f, rest, sizeof(rest), collect, &s), 0);
        CHECK_EQ_INT(s.count, 4);
        CHECK_EQ_INT(f.len, 0);
    }
    psgw_framer_free(&f);
}

static void test_oversize_and_abort(void)
{
    psgw_framer f;
    sink s = { 0 };
    unsigned char big[4] = { 0, 0x10, 0, 0 }; /* 1 MiB */
    unsigned char buf[64];
    size_t n = 0;

    psgw_framer_init(&f, 1024);
    CHECK_EQ_INT(psgw_framer_push(&f, big, 4, collect, &s), -1);
    CHECK_EQ_INT(s.count, 0);
    psgw_framer_free(&f);

    n += make(buf + n, "x");
    n += make(buf + n, "y");
    s.stop_after = 1;
    psgw_framer_init(&f, 0);
    CHECK_EQ_INT(psgw_framer_push(&f, buf, n, collect, &s), 7);
    CHECK_EQ_INT(s.count, 1);
    psgw_framer_free(&f);
}

int main(void)
{
    RUN(test_byte_by_byte);
    RUN(test_many_in_one);
    RUN(test_oversize_and_abort);
    return test_summary("test_framer");
}
