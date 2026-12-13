#ifndef CONTAINER_HELPER_MEMORY_H
#define CONTAINER_HELPER_MEMORY_H

/*
 * memory: --memory-limit (SPEC §4.1, F-03 .. F-07).
 * Design: docs/DESIGN.md, section "Module memory".
 */

#include "procfs.h"

/*
 * MemTotal from `root`/proc/meminfo, in bytes (kB × 1024).
 * CH_ERR_NOENT / CH_ERR_IO if the file cannot be read, CH_ERR_FORMAT if there is no
 * valid, positive MemTotal (or it overflows 64 bits after the conversion).
 */
[[nodiscard]] ch_status ch_memory_total(const char *root, uint64_t *bytes);

/*
 * The effective memory limit in bytes (SPEC §4.1): the smaller of the cgroup limit and
 * MemTotal. Missing, unreadable or malformed cgroup information means "no limit"
 * (F-07). Fails only if MemTotal cannot be determined (SPEC §7, exit 1).
 */
[[nodiscard]] ch_status ch_memory_limit(const char *root, uint64_t *bytes);

#endif /* CONTAINER_HELPER_MEMORY_H */
