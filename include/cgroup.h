#ifndef CONTAINER_HELPER_CGROUP_H
#define CONTAINER_HELPER_CGROUP_H

/*
 * cgroup: locate the cgroup of the own process for one controller (memory, cpu, cpuset),
 * shared by --memory-limit (SPEC §4.1) and --cpu-limit (SPEC §4.2).
 * Design: docs/DESIGN.md, section "Module cgroup".
 */

#include "procfs.h"

typedef struct ch_cgroup {
    int version;  /* 0 = no cgroup for this controller, 1 = cgroup v1, 2 = cgroup v2 */
    char *mount;  /* mount point of the hierarchy (process view), malloc'ed */
    char *dir;    /* the process's cgroup directory below `mount`, malloc'ed */
} ch_cgroup;

/*
 * Select the cgroup version for `controller` from `root`/proc/self/cgroup (SPEC §4.1
 * step 1, §4.2 step 1) and find its mount point in `mi`:
 *   - a line "N:<controllers>:<path>" whose controller list contains `controller`
 *     -> v1, mount = the "cgroup" filesystem with `controller` in its superblock options;
 *   - otherwise a line "0::<path>" -> v2, mount = the (last) "cgroup2" filesystem;
 *   - otherwise, or if no such mount exists -> version 0.
 * The cgroup path is made relative to the mount's root (field 4 of mountinfo) when it
 * lies below it. For v2, if the resulting directory does not exist, `dir` = `mount`.
 *
 * Returns CH_OK (also for version 0), CH_ERR_NOENT / CH_ERR_IO if /proc/self/cgroup
 * cannot be read (out->version is then 0), or CH_ERR_NOMEM.
 */
[[nodiscard]] ch_status ch_cgroup_find(const char *root, const ch_mountinfo *mi,
                                       const char *controller, ch_cgroup *out);

void ch_cgroup_free(ch_cgroup *cg);

/*
 * Read `file` in the cgroup directory; if it does not exist there and dir != mount,
 * read it at the mount root instead (SPEC §4.1 step 3, §4.2 step 3). The content is
 * right-trimmed.
 */
[[nodiscard]] ch_status ch_cgroup_read(const char *root, const ch_cgroup *cg,
                                       const char *file, char **out);

/*
 * Walk from cg->dir up to cg->mount (both included) and call `fn` with the content
 * (right-trimmed) of `file` at every level where it exists. Used for the v2 rules
 * "lowest value from <path> up to the mount root". Levels where the file is missing are
 * skipped; levels where it cannot be read are reported to fn with content == nullptr.
 */
typedef void ch_cgroup_visit_fn(const char *content, void *ctx);
[[nodiscard]] ch_status ch_cgroup_walk(const char *root, const ch_cgroup *cg, const char *file,
                                       ch_cgroup_visit_fn *fn, void *ctx);

#endif /* CONTAINER_HELPER_CGROUP_H */
