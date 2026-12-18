#include "psgw_link.h"
#include "test_util.h"

static void test_hello_roundtrip(void)
{
    uint8_t buf[512];
    psgw_link_hello h;
    size_t n = psgw_link_encode_hello(buf, sizeof(buf), "s3cret", "livingroom");
    size_t i;

    CHECK_EQ_INT(n, 10 + 6 + 10);
    for (i = 0; i < n; i++)
        CHECK_EQ_INT(psgw_link_decode_hello(buf, i, &h), 0);
    CHECK_EQ_INT(psgw_link_decode_hello(buf, n, &h), (int)n);
    CHECK(strcmp(h.token, "s3cret") == 0);
    CHECK(strcmp(h.group, "livingroom") == 0);

    n = psgw_link_encode_hello(buf, sizeof(buf), NULL, NULL);
    CHECK_EQ_INT(n, 10);
    CHECK_EQ_INT(psgw_link_decode_hello(buf, n + 3, &h), 10); /* trailing bytes are left for the caller */
    CHECK(h.token[0] == '\0' && h.group[0] == '\0');
}

static void test_hello_errors(void)
{
    uint8_t buf[512];
    psgw_link_hello h;
    char longgroup[PSGW_LINK_MAX_GROUP + 2];
    size_t n;

    /* A raw PSMS request frame (length prefix) is rejected right away. */
    {
        const uint8_t psms[] = { 0, 0, 0, 5 };
        CHECK_EQ_INT(psgw_link_decode_hello(psms, sizeof(psms), &h), -1);
        CHECK_EQ_INT(psgw_link_decode_hello(psms, 1, &h), -1);
    }
    n = psgw_link_encode_hello(buf, sizeof(buf), "t", "g");
    buf[4] = 9;
    CHECK_EQ_INT(psgw_link_decode_hello(buf, n, &h), -2);
    buf[4] = PSGW_LINK_VERSION;
    buf[5] = PSGW_LINK_MSG_HELLO_ACK;
    CHECK_EQ_INT(psgw_link_decode_hello(buf, n, &h), -1);
    buf[5] = PSGW_LINK_MSG_HELLO;
    buf[8] = 0xFF; /* group length way too big */
    CHECK_EQ_INT(psgw_link_decode_hello(buf, n, &h), -3);

    memset(longgroup, 'x', sizeof(longgroup) - 1);
    longgroup[sizeof(longgroup) - 1] = '\0';
    CHECK_EQ_INT(psgw_link_encode_hello(buf, sizeof(buf), "", longgroup), 0);
    CHECK_EQ_INT(psgw_link_encode_hello(buf, 5, "", ""), 0);
}

static void test_ack(void)
{
    uint8_t a[PSGW_LINK_ACK_SIZE];
    psgw_link_status st;

    psgw_link_encode_ack(a, PSGW_LINK_AUTH_FAILED);
    CHECK_EQ_INT(psgw_link_decode_ack(a, 7, &st), 0);
    CHECK_EQ_INT(psgw_link_decode_ack(a, 8, &st), 8);
    CHECK_EQ_INT(st, PSGW_LINK_AUTH_FAILED);
    a[0] = 'X';
    CHECK_EQ_INT(psgw_link_decode_ack(a, 8, &st), -1);
    CHECK(strlen(psgw_link_status_str(PSGW_LINK_UPSTREAM_UNAVAILABLE)) > 0);
}

static void test_token_equal(void)
{
    CHECK(psgw_link_token_equal("", ""));
    CHECK(psgw_link_token_equal("abc", "abc"));
    CHECK(!psgw_link_token_equal("abc", "abd"));
    CHECK(!psgw_link_token_equal("abc", "abcd"));
    CHECK(!psgw_link_token_equal("", "a"));
}

int main(void)
{
    RUN(test_hello_roundtrip);
    RUN(test_hello_errors);
    RUN(test_ack);
    RUN(test_token_equal);
    return test_summary("test_link");
}
