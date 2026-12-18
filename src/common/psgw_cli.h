#ifndef PSGW_CLI_H
#define PSGW_CLI_H

/*
 * Tiny option parser shared by both executables.
 * Accepts "--name value", "--name=value", boolean flags and "--config FILE"
 * where FILE holds "name = value" lines ('#' or ';' start a comment).
 * Command-line values override values read from the config file.
 */

#define PSGW_CLI_MAX_OPTS 16

typedef struct {
    const char *name;      /* long name without dashes */
    char shortname;        /* 0 if none */
    int is_flag;           /* 1 = boolean, takes no value */
    const char *help;
    const char *def;       /* default shown in --help */
    char value[512];
    int set;
} psgw_cli_opt;

/* Returns 0 to continue, 1 if --help/--version was printed, -1 on error (message printed). */
int psgw_cli_parse(int argc, char **argv, psgw_cli_opt *opts, int nopts,
                   const char *prog, const char *summary);

const char *psgw_cli_get(const psgw_cli_opt *opts, int nopts, const char *name);
int psgw_cli_flag(const psgw_cli_opt *opts, int nopts, const char *name);

#endif
