#ifndef CONTAINER_HELPER_ROOTFS_H
#define CONTAINER_HELPER_ROOTFS_H

/*
 * rootfs: --read-only-root (SPEC §4.5, F-22 .. F-24).
 * Design: docs/DESIGN.md, section "Module rootfs".
 */

#include "procfs.h"

/*
 * From parsed mountinfo: the last mount at "/" decides; read-only if "ro" is a whole
 * item of its per-mount or superblock options. CH_ERR_FORMAT if there is no mount at "/".
 */
[[nodiscard]] ch_status ch_read_only_root_mi(const ch_mountinfo *mi, bool *read_only);

/* Same, reading `root`/proc/self/mountinfo. Any error means exit 3 (SPEC §7). */
[[nodiscard]] ch_status ch_read_only_root(const char *root, bool *read_only);

#endif /* CONTAINER_HELPER_ROOTFS_H */
