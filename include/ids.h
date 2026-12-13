#ifndef CONTAINER_HELPER_IDS_H
#define CONTAINER_HELPER_IDS_H

/*
 * ids: effective UID/GID and supplementary GIDs of the own process
 * (SPEC.md §4.6, F-25 .. F-29). Design: docs/DESIGN.md, section "Module ids".
 *
 * Source: geteuid(), getegid(), getgroups() (SPEC §4.6, §5.2). No file is read.
 *
 * Layers:
 *   - pure logic, no libc calls, testable with hand-built lists:
 *       ch_ids_normalize, ch_ids_group_ids
 *   - the getgroups() call protocol (size query, allocation, retry), with the
 *     getgroups-like function injected so tests can simulate races and failures:
 *       ch_ids_fetch_groups
 *   - thin libc wrappers used by src/main.c:
 *       ch_ids_uid, ch_ids_gid, ch_ids_supplementary
 *
 * Library code never prints; src/main.c maps ch_ids_status to messages and exit codes.
 * All IDs are plain numbers as seen in the process's user namespace (F-28: no name lookup).
 */

#include <stddef.h>
#include <stdint.h>

typedef enum ch_ids_status {
    CH_IDS_OK = 0,
    CH_IDS_ERR_SYS,         /* getgroups() failed (or kept failing with EINVAL after all
                             * retries); errno is preserved from the failing call */
    CH_IDS_ERR_NOMEM,       /* allocation failed or size computation overflowed;
                             * errno == ENOMEM */
    CH_IDS_ERR_INVALID_ARG, /* nullptr out-parameter, or nullptr list with count > 0 */
} ch_ids_status;

/*
 * Signature of getgroups(2) with gid_t spelled as uint32_t. src/ids.c asserts at
 * compile time that gid_t is uint32_t, so the libc `getgroups` itself has this type.
 * Contract (same as getgroups): size == 0 -> return the number of groups, list unused;
 * size > 0 -> store at most `size` GIDs in list and return how many, or return -1 with
 * errno = EINVAL if more than `size` would be needed; -1 with another errno = failure.
 */
typedef int ch_ids_getgroups_fn(int size, uint32_t list[]);

/* ---- thin libc wrappers ------------------------------------------------------ */

/* F-25: effective UID, geteuid(). Cannot fail. */
[[nodiscard]] uint32_t ch_ids_uid(void);

/* F-26, F-29: effective GID, getegid(). Cannot fail. */
[[nodiscard]] uint32_t ch_ids_gid(void);

/*
 * F-27, F-29: the supplementary GIDs of the own process, sorted ascending and
 * deduplicated. Exactly ch_ids_fetch_groups(getgroups, groups, count).
 */
[[nodiscard]] ch_ids_status ch_ids_supplementary(uint32_t **groups, size_t *count);

/* ---- getgroups() call protocol ----------------------------------------------- */

/*
 * F-27: call `fn` following the protocol in docs/DESIGN.md "Module ids / Calling
 * getgroups()": size query, allocation, retry on EINVAL (list grew between the calls),
 * then ch_ids_normalize.
 *
 * On CH_IDS_OK: *groups is a malloc'd array owned by the caller (release with free()),
 *   holding *count sorted, unique GIDs; *groups == nullptr iff *count == 0.
 * On error: *groups = nullptr, *count = 0 (when those pointers are non-null);
 *   nothing stays allocated. errno as described for ch_ids_status.
 * fn == nullptr, groups == nullptr or count == nullptr -> CH_IDS_ERR_INVALID_ARG.
 */
[[nodiscard]] ch_ids_status ch_ids_fetch_groups(ch_ids_getgroups_fn *fn,
                                                uint32_t **groups, size_t *count);

/* ---- pure logic --------------------------------------------------------------- */

/*
 * F-27: sort groups[0..count) ascending in place and remove duplicates.
 * Returns the new number of elements (<= count); elements after it are unspecified.
 * groups may be nullptr only if count == 0 (then returns 0). Never allocates, never fails.
 */
[[nodiscard]] size_t ch_ids_normalize(uint32_t *groups, size_t count);

/*
 * F-29 (`--group-ids`, like `id -G`): build
 *   [ egid, then the supplementary GIDs ascending, unique, without egid ].
 * `suppl` may be raw (unsorted, with duplicates, may contain egid); it is not modified.
 * suppl may be nullptr only if nsuppl == 0.
 *
 * On CH_IDS_OK: *list is a new malloc'd array owned by the caller (release with free()),
 *   *count >= 1, (*list)[0] == egid.
 * On error (CH_IDS_ERR_NOMEM, CH_IDS_ERR_INVALID_ARG): *list = nullptr, *count = 0
 *   (when those pointers are non-null); nothing stays allocated.
 */
[[nodiscard]] ch_ids_status ch_ids_group_ids(uint32_t egid,
                                             const uint32_t *suppl, size_t nsuppl,
                                             uint32_t **list, size_t *count);

/* Static, human-readable description of a status, e.g. "getgroups failed".
 * Never nullptr; unknown values give "unknown error". */
[[nodiscard]] const char *ch_ids_strerror(ch_ids_status status);

#endif /* CONTAINER_HELPER_IDS_H */
