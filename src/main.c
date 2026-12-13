#include <errno.h>
#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "caps.h"
#include "cpu.h"
#include "ids.h"
#include "memory.h"
#include "privileged.h"
#include "rootfs.h"
#include "version.h"

typedef enum command {
    CMD_NONE = 0,
    CMD_HELP,
    CMD_VERSION,
    CMD_USER_ID,
    CMD_GROUP_ID,
    CMD_SUPPL_GROUP_IDS,
    CMD_GROUP_IDS,
    CMD_MEMORY_LIMIT,
    CMD_CPU_LIMIT,
    CMD_CAPS,
    CMD_CAP,            // one or more --cap-<name>
    CMD_PRIVILEGED,
    CMD_READ_ONLY_ROOT,
} command;

constexpr int EXIT_UNDETERMINED = 3; // SPEC §5.3: checks only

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
    { "--memory-limit",           CMD_MEMORY_LIMIT },
    { "--cpu-limit",              CMD_CPU_LIMIT },
    { "--caps",                   CMD_CAPS },
    { "--privileged",             CMD_PRIVILEGED },
    { "--read-only-root",         CMD_READ_ONLY_ROOT },
};

static const char CAP_PREFIX[] = "--cap-";

static void usage(FILE *out)
{
    fprintf(out,
            "Usage: container-helper <command>\n"
            "\n"
            "Commands:\n"
            "  --help                    show help\n"
            "  --version                 show version\n"
            "  --memory-limit            print the effective memory limit in bytes\n"
            "  --cpu-limit               print the effective number of CPUs\n"
            "  --caps                    print the effective capabilities, one per line\n"
            "  --cap-<name>              check a capability (yes/no, exit 0/1), repeatable;\n"
            "                            e.g. --cap-net_admin --cap-net_raw\n"
            "  --privileged              check for a --privileged container (yes/no, exit 0/1)\n"
            "  --read-only-root          check whether / is mounted read-only (yes/no, exit 0/1)\n"
            "  --user-id                 print the effective UID\n"
            "  --group-id                print the effective GID\n"
            "  --supplemental-group-ids  print the supplementary GIDs, one per line\n"
            "  --group-ids               print all GIDs (effective first, then supplementary),\n"
            "                            one per line\n");
}

static command lookup(const char *arg)
{
    if (strncmp(arg, CAP_PREFIX, sizeof CAP_PREFIX - 1) == 0 && strcmp(arg, "--caps") != 0)
        return CMD_CAP;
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

// For checks (--cap-<name>, --privileged, --read-only-root) a write error is exit 3.
static int finish_check(const char *opt, int code)
{
    return finish_output(opt) == 0 ? code : EXIT_UNDETERMINED;
}

static void read_error(const char *opt, const char *what, ch_status st)
{
    if (st == CH_ERR_IO)
        fprintf(stderr, "container-helper: %s: %s: %s\n", opt, what, strerror(errno));
    else
        fprintf(stderr, "container-helper: %s: %s: %s\n", opt, what, ch_strerror(st));
}

// F-03 .. F-07, SPEC §4.1
static int run_memory_limit(const char *opt)
{
    uint64_t bytes;
    ch_status st = ch_memory_limit(nullptr, &bytes);
    if (st != CH_OK) {
        read_error(opt, "/proc/meminfo: MemTotal", st);
        return 1;
    }
    printf("%" PRIu64 "\n", bytes);
    return finish_output(opt);
}

// F-08 .. F-12, SPEC §4.2
static int run_cpu_limit(const char *opt)
{
    uint64_t cpus;
    long os = ch_cpu_os_count();
    if (ch_cpu_limit(nullptr, os, &cpus) != CH_OK) {
        fprintf(stderr, "container-helper: %s: cannot determine the number of online CPUs\n", opt);
        return 1;
    }
    printf("%" PRIu64 "\n", cpus);
    return finish_output(opt);
}

// F-13, SPEC §4.3
static int run_caps(const char *opt)
{
    uint64_t mask;
    ch_status st = ch_caps_read(nullptr, "CapEff", &mask);
    if (st != CH_OK) {
        read_error(opt, "/proc/self/status: CapEff", st);
        return 1;
    }
    for (int i = 0; i < 64; i++) {
        if ((mask >> i) & 1u) {
            const char *name = ch_cap_name(i);
            if (name != nullptr)
                printf("%s\n", name);
            else
                printf("%d\n", i);
        }
    }
    return finish_output(opt);
}

// F-14 .. F-17, SPEC §4.3. caps[i] are the already validated capability numbers.
static int run_cap(const int *caps, int ncaps, const char *opt)
{
    uint64_t mask;
    ch_status st = ch_caps_read(nullptr, "CapEff", &mask);
    if (st != CH_OK) {
        read_error(opt, "/proc/self/status: CapEff", st);
        return EXIT_UNDETERMINED;
    }
    bool all = true;
    for (int i = 0; i < ncaps; i++) {
        bool yes = (mask >> caps[i]) & 1u;
        all = all && yes;
        printf("%s %s\n", ch_cap_name(caps[i]), yes ? "yes" : "no");
    }
    return finish_check(opt, all ? 0 : 1);
}

// F-18 .. F-21, SPEC §4.4
static int run_privileged(const char *opt)
{
    bool yes;
    ch_status st = ch_privileged(nullptr, &yes, nullptr);
    if (st != CH_OK) {
        read_error(opt, "/proc/self/status, /proc/sys/kernel/cap_last_cap or /proc/self/mountinfo", st);
        return EXIT_UNDETERMINED;
    }
    printf("%s\n", yes ? "yes" : "no");
    return finish_check(opt, yes ? 0 : 1);
}

// F-22 .. F-24, SPEC §4.5
static int run_read_only_root(const char *opt)
{
    bool ro;
    ch_status st = ch_read_only_root(nullptr, &ro);
    if (st == CH_ERR_FORMAT) {
        fprintf(stderr, "container-helper: %s: /proc/self/mountinfo: no mount at /\n", opt);
        return EXIT_UNDETERMINED;
    }
    if (st != CH_OK) {
        read_error(opt, "/proc/self/mountinfo", st);
        return EXIT_UNDETERMINED;
    }
    printf("%s\n", ro ? "yes" : "no");
    return finish_check(opt, ro ? 0 : 1);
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

    // Pass 1: validate all arguments; exactly one command allowed, except that
    // --cap-<name> may be repeated (F-17).
    command cmd = CMD_NONE;
    const char *cmd_opt = nullptr;
    for (int i = 1; i < argc; i++) {
        command c = lookup(argv[i]);
        if (c == CMD_NONE) {
            fprintf(stderr, "container-helper: unknown option '%s'\n", argv[i]);
            usage(stderr);
            return 2;
        }
        if (cmd != CMD_NONE && !(cmd == CMD_CAP && c == CMD_CAP)) {
            fprintf(stderr, "container-helper: %s cannot be combined with %s\n",
                    argv[i], cmd_opt);
            return 2;
        }
        if (cmd == CMD_NONE) {
            cmd = c;
            cmd_opt = argv[i];
        }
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
    case CMD_MEMORY_LIMIT:
        return run_memory_limit(cmd_opt);
    case CMD_CPU_LIMIT:
        return run_cpu_limit(cmd_opt);
    case CMD_CAPS:
        return run_caps(cmd_opt);
    case CMD_CAP: {
        // All names are validated before anything is printed (SPEC §4.3, F-16).
        int *caps = malloc((size_t)argc * sizeof *caps);
        if (caps == nullptr) {
            fprintf(stderr, "container-helper: %s: out of memory\n", cmd_opt);
            return EXIT_UNDETERMINED;
        }
        int n = 0;
        bool unknown = false;
        for (int i = 1; i < argc; i++) {
            const char *name = argv[i] + sizeof CAP_PREFIX - 1;
            int cap = ch_cap_lookup(name);
            if (cap < 0) {
                fprintf(stderr, "container-helper: unknown capability '%s' in %s\n",
                        name, argv[i]);
                unknown = true;
            }
            caps[n++] = cap;
        }
        int code = unknown ? 2 : run_cap(caps, n, cmd_opt);
        free(caps);
        return code;
    }
    case CMD_PRIVILEGED:
        return run_privileged(cmd_opt);
    case CMD_READ_ONLY_ROOT:
        return run_read_only_root(cmd_opt);
    case CMD_NONE:
        break;
    }
    usage(stdout);
    return finish_output("usage");
}
