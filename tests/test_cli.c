#include "psgw_cli.h"
#include "test_util.h"

static psgw_cli_opt base_opts[] = {
    { "gateway", 'g', 0, "", NULL, "", 0 },
    { "listen", 'l', 0, "", "127.0.0.1:9512", "", 0 },
    { "token", 't', 0, "", NULL, "", 0 },
    { "verbose", 'v', 1, "", NULL, "", 0 },
};

static void reset(psgw_cli_opt *o, int n)
{
    memcpy(o, base_opts, sizeof(base_opts));
    (void)n;
}

static void test_args(void)
{
    psgw_cli_opt o[4];
    char *argv[] = { "prog", "-g", "10.0.0.2:9513", "--token=abc", "-v" };
    reset(o, 4);
    CHECK_EQ_INT(psgw_cli_parse(5, argv, o, 4, "prog", ""), 0);
    CHECK(strcmp(psgw_cli_get(o, 4, "gateway"), "10.0.0.2:9513") == 0);
    CHECK(strcmp(psgw_cli_get(o, 4, "token"), "abc") == 0);
    CHECK(strcmp(psgw_cli_get(o, 4, "listen"), "127.0.0.1:9512") == 0);
    CHECK(psgw_cli_flag(o, 4, "verbose"));
}

static void test_errors(void)
{
    psgw_cli_opt o[4];
    char *a1[] = { "prog", "--nope" };
    char *a2[] = { "prog", "--gateway" };
    reset(o, 4);
    CHECK_EQ_INT(psgw_cli_parse(2, a1, o, 4, "prog", ""), -1);
    reset(o, 4);
    CHECK_EQ_INT(psgw_cli_parse(2, a2, o, 4, "prog", ""), -1);
}

static void test_config_file(void)
{
    psgw_cli_opt o[4];
    const char *path = "test_cli_config.ini";
    FILE *f = fopen(path, "w");
    char *argv[] = { "prog", "--config", (char *)path, "--token", "fromcli" };

    CHECK(f != NULL);
    if (!f) return;
    fputs("# comment\n[client]\ngateway = 192.168.1.5:9513\ntoken = \"fromfile\"\nverbose = yes\n", f);
    fclose(f);
    reset(o, 4);
    CHECK_EQ_INT(psgw_cli_parse(5, argv, o, 4, "prog", ""), 0);
    CHECK(strcmp(psgw_cli_get(o, 4, "gateway"), "192.168.1.5:9513") == 0);
    CHECK(strcmp(psgw_cli_get(o, 4, "token"), "fromcli") == 0);
    CHECK(psgw_cli_flag(o, 4, "verbose"));
    remove(path);
}

int main(void)
{
    RUN(test_args);
    RUN(test_errors);
    RUN(test_config_file);
    return test_summary("test_cli");
}
