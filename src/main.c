#include <errno.h>
#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ids.h"
#include "version.h"

typedef enum command {
    CMD_NONE = 0,
    CMD_HELP,
    CMD_VERSION,
    CMD_USER_ID,
    CMD_GROUP_ID,
    CMD_SUPPL_GROUP_IDS,
    CMD_GROUP_IDS,
} command;

static const struct {
    const char *name;
    command     cmd;
} options[] = {
    { "--help",                   CMD_HELP },
    { "--version",                CMD_VERSION },
    { "--user-id",                CMD_USER_ID },
    { "--group-id",               CMD_GROUP_ID },
    { "--supplemental-group-ids", CMD_SUPPL_GROUP_IDS },
    { "--group-ids",              CMD_GROUP_IDS },
};

static void usage(FILE *out)
{
    fprintf(out,
            "Usage: container-helper <command>\n"
            "\n"
            "Commands:\n"
            "  --help                    show help\n"
            "  --version                 show version\n"
            "  --user-id                 print the effective UID\n"
            "  --group-id                print the effective GID\n"
            "  --supplemental-group-ids  print the supplementary GIDs, one per line\n"
            "  --group-ids               print all GIDs (effective first, then supplementary),\n"
            "                            one per line\n");
}

static command lookup(const char *arg)
{
    for (size_t i = 0; i < sizeof options / sizeof options[0]; i++) {
        if (strcmp(arg, options[i].name) == 0)
            return options[i].cmd;
    }
    return CMD_NONE;
}

// Read errno immediately; called right after the failing ids call.
static int ids_error(const char *opt, ch_ids_status st, int err)
{
    if (st == CH_IDS_ERR_SYS)
        fprintf(stderr, "container-helper: %s: getgroups: %s\n", opt, strerror(err));
    else if (st == CH_IDS_ERR_NOMEM)
        fprintf(stderr, "container-helper: %s: out of memory\n", opt);
    else
        fprintf(stderr, "container-helper: %s: %s\n", opt, ch_ids_strerror(st));
    return 1;
}

static int finish_output(const char *opt)
{
    if (fflush(stdout) == EOF || ferror(stdout)) {
        fprintf(stderr, "container-helper: %s: write error: %s\n", opt, strerror(errno));
        return 1;
    }
    return 0;
}

// F-25 .. F-29
static int run_ids(command cmd, const char *opt)
{
    uint32_t *groups = nullptr;
    size_t ngroups = 0;
    uint32_t *list = nullptr;
    size_t count = 0;
    uint32_t gid = 0;

    if (cmd == CMD_GROUP_ID || cmd == CMD_GROUP_IDS)
        gid = ch_ids_gid();

    if (cmd == CMD_SUPPL_GROUP_IDS || cmd == CMD_GROUP_IDS) {
        ch_ids_status st = ch_ids_supplementary(&groups, &ngroups);
        if (st != CH_IDS_OK) {
            int err = errno;
            free(groups);
            return ids_error(opt, st, err);
        }
    }
    if (cmd == CMD_GROUP_IDS) {
        ch_ids_status st = ch_ids_group_ids(gid, groups, ngroups, &list, &count);
        if (st != CH_IDS_OK) {
            int err = errno;
            free(groups);
            free(list);
            return ids_error(opt, st, err);
        }
    }

    switch (cmd) {
    case CMD_USER_ID:
        printf("%" PRIu32 "\n", ch_ids_uid());
        break;
    case CMD_GROUP_ID:
        printf("%" PRIu32 "\n", gid);
        break;
    case CMD_SUPPL_GROUP_IDS:
        for (size_t i = 0; i < ngroups; i++)
            printf("%" PRIu32 "\n", groups[i]);
        break;
    case CMD_GROUP_IDS:
        for (size_t i = 0; i < count; i++)
            printf("%" PRIu32 "\n", list[i]);
        break;
    default:
        break;
    }

    free(groups);
    free(list);
    return finish_output(opt);
}

int main(int argc, char *argv[])
{
    if (argc < 2) {
        usage(stdout);
        return finish_output("usage");
    }

    // Pass 1: validate all arguments; exactly one command allowed.
    command cmd = CMD_NONE;
    const char *cmd_opt = nullptr;
    for (int i = 1; i < argc; i++) {
        command c = lookup(argv[i]);
        if (c == CMD_NONE) {
            fprintf(stderr, "container-helper: unknown option '%s'\n", argv[i]);
            usage(stderr);
            return 2;
        }
        if (cmd != CMD_NONE) {
            fprintf(stderr, "container-helper: %s cannot be combined with %s\n",
                    argv[i], cmd_opt);
            return 2;
        }
        cmd = c;
        cmd_opt = argv[i];
    }

    // Pass 2: run it.
    switch (cmd) {
    case CMD_HELP:
        usage(stdout);
        return finish_output(cmd_opt);
    case CMD_VERSION:
        printf("container-helper %s\n", ch_version());
        return finish_output(cmd_opt);
    case CMD_USER_ID:
    case CMD_GROUP_ID:
    case CMD_SUPPL_GROUP_IDS:
    case CMD_GROUP_IDS:
        return run_ids(cmd, cmd_opt);
    case CMD_NONE:
        break;
    }
    usage(stdout);
    return finish_output("usage");
}
