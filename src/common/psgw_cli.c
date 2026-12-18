#include "psgw_cli.h"
#include "psgw_version.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

static psgw_cli_opt *find_long(psgw_cli_opt *opts, int n, const char *name, size_t len)
{
    int i;
    for (i = 0; i < n; i++)
        if (strlen(opts[i].name) == len && strncmp(opts[i].name, name, len) == 0)
            return &opts[i];
    return NULL;
}

static psgw_cli_opt *find_short(psgw_cli_opt *opts, int n, char c)
{
    int i;
    for (i = 0; i < n; i++)
        if (opts[i].shortname && opts[i].shortname == c)
            return &opts[i];
    return NULL;
}

static void set_value(psgw_cli_opt *o, const char *v)
{
    snprintf(o->value, sizeof(o->value), "%s", v ? v : "1");
    o->set = 1;
}

static void usage(const psgw_cli_opt *opts, int n, const char *prog, const char *summary)
{
    int i;
    printf("%s %s\n%s\n\nUsage: %s [options]\n\nOptions:\n", prog, PSGW_VERSION_STRING, summary, prog);
    for (i = 0; i < n; i++) {
        char lhs[64];
        if (opts[i].shortname)
            snprintf(lhs, sizeof(lhs), "-%c, --%s%s", opts[i].shortname, opts[i].name, opts[i].is_flag ? "" : " VALUE");
        else
            snprintf(lhs, sizeof(lhs), "    --%s%s", opts[i].name, opts[i].is_flag ? "" : " VALUE");
        printf("  %-28s %s", lhs, opts[i].help);
        if (opts[i].def)
            printf(" (default: %s)", opts[i].def);
        printf("\n");
    }
    printf("  %-28s %s\n", "    --config FILE", "read options from FILE (name = value per line)");
    printf("  %-28s %s\n", "-h, --help", "show this help");
    printf("  %-28s %s\n", "    --version", "show the version");
}

static char *trim(char *s)
{
    char *e;
    while (*s && isspace((unsigned char)*s)) s++;
    e = s + strlen(s);
    while (e > s && isspace((unsigned char)e[-1])) *--e = '\0';
    return s;
}

static int load_config(const char *path, psgw_cli_opt *opts, int n, int *cli_set)
{
    FILE *f = fopen(path, "r");
    char line[1024];
    int lineno = 0;

    if (!f) {
        fprintf(stderr, "error: cannot open config file '%s'\n", path);
        return -1;
    }
    while (fgets(line, sizeof(line), f)) {
        char *s = trim(line), *eq, *key, *val;
        psgw_cli_opt *o;
        lineno++;
        if (*s == '\0' || *s == '#' || *s == ';' || *s == '[')
            continue;
        eq = strchr(s, '=');
        if (!eq) {
            fprintf(stderr, "error: %s:%d: expected 'name = value'\n", path, lineno);
            fclose(f);
            return -1;
        }
        *eq = '\0';
        key = trim(s);
        val = trim(eq + 1);
        if (strlen(val) >= 2 && (val[0] == '"' || val[0] == '\'') && val[strlen(val) - 1] == val[0]) {
            val[strlen(val) - 1] = '\0';
            val++;
        }
        o = find_long(opts, n, key, strlen(key));
        if (!o) {
            fprintf(stderr, "error: %s:%d: unknown option '%s'\n", path, lineno, key);
            fclose(f);
            return -1;
        }
        if (cli_set[o - opts])
            continue; /* command line wins */
        if (o->is_flag) {
            if (strcmp(val, "1") == 0 || strcmp(val, "true") == 0 || strcmp(val, "yes") == 0 || strcmp(val, "on") == 0)
                set_value(o, "1");
            else
                o->set = 0;
        } else {
            set_value(o, val);
        }
    }
    fclose(f);
    return 0;
}

int psgw_cli_parse(int argc, char **argv, psgw_cli_opt *opts, int nopts,
                   const char *prog, const char *summary)
{
    int cli_set[PSGW_CLI_MAX_OPTS] = { 0 };
    const char *config = NULL;
    int i;

    for (i = 1; i < argc; i++) {
        const char *a = argv[i];
        psgw_cli_opt *o = NULL;
        const char *inline_val = NULL;

        if (strcmp(a, "-h") == 0 || strcmp(a, "--help") == 0 || strcmp(a, "/?") == 0) {
            usage(opts, nopts, prog, summary);
            return 1;
        }
        if (strcmp(a, "--version") == 0) {
            printf("%s %s\n", prog, PSGW_VERSION_STRING);
            return 1;
        }
        if (strncmp(a, "--config", 8) == 0 && (a[8] == '\0' || a[8] == '=')) {
            if (a[8] == '=') config = a + 9;
            else if (i + 1 < argc) config = argv[++i];
            else { fprintf(stderr, "error: --config needs a value\n"); return -1; }
            continue;
        }
        if (a[0] == '-' && a[1] == '-') {
            const char *eq = strchr(a + 2, '=');
            size_t len = eq ? (size_t)(eq - (a + 2)) : strlen(a + 2);
            o = find_long(opts, nopts, a + 2, len);
            if (eq) inline_val = eq + 1;
        } else if (a[0] == '-' && a[1] && a[2] == '\0') {
            o = find_short(opts, nopts, a[1]);
        }
        if (!o) {
            fprintf(stderr, "error: unknown option '%s' (see --help)\n", a);
            return -1;
        }
        if (o->is_flag) {
            set_value(o, "1");
        } else if (inline_val) {
            set_value(o, inline_val);
        } else if (i + 1 < argc) {
            set_value(o, argv[++i]);
        } else {
            fprintf(stderr, "error: option '%s' needs a value\n", a);
            return -1;
        }
        cli_set[o - opts] = 1;
    }

    if (config && load_config(config, opts, nopts, cli_set) != 0)
        return -1;

    for (i = 0; i < nopts; i++)
        if (!opts[i].set && opts[i].def && !opts[i].is_flag)
            snprintf(opts[i].value, sizeof(opts[i].value), "%s", opts[i].def);
    return 0;
}

const char *psgw_cli_get(const psgw_cli_opt *opts, int nopts, const char *name)
{
    int i;
    for (i = 0; i < nopts; i++)
        if (strcmp(opts[i].name, name) == 0)
            return opts[i].value[0] ? opts[i].value : NULL;
    return NULL;
}

int psgw_cli_flag(const psgw_cli_opt *opts, int nopts, const char *name)
{
    int i;
    for (i = 0; i < nopts; i++)
        if (strcmp(opts[i].name, name) == 0)
            return opts[i].set;
    return 0;
}
