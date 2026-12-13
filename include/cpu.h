#ifndef CONTAINER_HELPER_CPU_H
#define CONTAINER_HELPER_CPU_H

/*
 * cpu: --cpu-limit (SPEC §4.2, F-08 .. F-12).
 * Design: docs/DESIGN.md, section "Module cpu".
 */

#include "procfs.h"

/* Number of online CPUs, sysconf(_SC_NPROCESSORS_ONLN); ≤ 0 if unavailable. */
[[nodiscard]] long ch_cpu_os_count(void);

/*
 * Count the CPUs in a kernel CPU list such as "0-2,5" (→ 4). Whitespace at the end
 * is allowed. CH_ERR_FORMAT for an empty or malformed list (also "3-1").
 */
[[nodiscard]] ch_status ch_cpu_list_count(const char *list, uint64_t *count);

/*
 * Parse a cgroup v2 cpu.max line "<quota> <period>" into a whole number of CPUs,
 * rounded up. *limited = false for quota "max". CH_ERR_FORMAT if malformed, period 0
 * or quota ≤ 0 (SPEC §7).
 */
[[nodiscard]] ch_status ch_cpu_parse_max(const char *line, bool *limited, uint64_t *cpus);

/*
 * The effective number of CPUs (SPEC §4.2): the smallest of the quota (rounded up),
 * the cpuset count and `os_cpus`, at least 1. `os_cpus` is normally ch_cpu_os_count();
 * tests pass a fixed value. Missing, unreadable or malformed cgroup files are ignored.
 * Fails (CH_ERR_IO) only if os_cpus ≤ 0 (SPEC §7, exit 1).
 */
[[nodiscard]] ch_status ch_cpu_limit(const char *root, long os_cpus, uint64_t *cpus);

#endif /* CONTAINER_HELPER_CPU_H */
