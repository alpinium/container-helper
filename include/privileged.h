#ifndef CONTAINER_HELPER_PRIVILEGED_H
#define CONTAINER_HELPER_PRIVILEGED_H

/*
 * privileged: --privileged (SPEC §4.4, F-18 .. F-21).
 * Design: docs/DESIGN.md, section "Module privileged".
 */

#include "procfs.h"

/* Result of each check of SPEC §4.4, for tests and diagnostics. */
typedef struct ch_privileged_checks {
    bool all_caps;        /* 1. every bit 0..cap_last_cap set in CapBnd */
    bool seccomp_off;     /* 2. Seccomp: 0, or no Seccomp: line */
    bool unconfined;      /* 3. AppArmor unconfined or not active */
    bool sys_writable;    /* 4. /sys mounted rw */
    bool no_masked_proc;  /* 5. no separate mounts at masked / read-only /proc paths */
} ch_privileged_checks;

/*
 * Run all checks against `root`. *privileged = all checks pass; `checks` may be nullptr.
 * Errors (exit 3, SPEC §7): /proc/self/status unreadable or without a valid CapBnd,
 * /proc/sys/kernel/cap_last_cap missing / unreadable / malformed (or > 63),
 * /proc/self/mountinfo missing or unreadable.
 */
[[nodiscard]] ch_status ch_privileged(const char *root, bool *privileged,
                                      ch_privileged_checks *checks);

#endif /* CONTAINER_HELPER_PRIVILEGED_H */
