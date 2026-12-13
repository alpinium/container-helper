# Design: container-helper

> **How** the program implements [SPEC.md](SPEC.md). One section per module.
> Requirement IDs (`F-xx`, `N-xx`) refer to SPEC.md.

## Module `ids` (SPEC 0.12 §4.6: F-25, F-26, F-27, F-28, F-29)

Commands: `--user-id`, `--group-id`, `--supplemental-group-ids`, `--group-ids`.

Source (SPEC §4.6, §5.2): `geteuid()`, `getegid()`, `getgroups()`. **No file is read**
(an earlier design parsed `/proc/self/status`; SPEC 0.11 replaced it). F-28 only forbids *name lookup*
(`getpwuid`, `getgrgid`, `/etc/passwd`, `/etc/group`); calling `geteuid()`/`getegid()`/
`getgroups()` is exactly what the SPEC requires. The numbers these calls return are already
the IDs as seen in the process's own user namespace.

### Files

| File | Owner | Content |
|------|-------|---------|
| `include/ids.h` | architect | public API (final; do not change without updating this section) |
| `src/ids.c` | programmer | implementation; no printing, no `exit()` |
| `src/main.c` | programmer | CLI parsing, printing, exit codes (see "CLI integration") |
| `tests/test_ids.c` | tester | unit tests against hand-built lists and a fake `getgroups` |

### API overview

| Function | Layer | Serves | Notes |
|----------|-------|--------|-------|
| `ch_ids_uid()` | libc wrapper | F-25, F-28 | `return (uint32_t)geteuid();` cannot fail |
| `ch_ids_gid()` | libc wrapper | F-26, F-29, F-28 | `return (uint32_t)getegid();` cannot fail |
| `ch_ids_supplementary(&g, &n)` | libc wrapper | F-27, F-29 | `ch_ids_fetch_groups(getgroups, &g, &n)` |
| `ch_ids_fetch_groups(fn, &g, &n)` | protocol | F-27, §7 | size query, allocate, retry, normalize; `fn` injectable for tests |
| `ch_ids_normalize(g, n)` | pure | F-27 | in-place sort ascending + dedup, returns new count |
| `ch_ids_group_ids(egid, s, n, &l, &c)` | pure | F-29 | `[egid, normalized s without egid]` |
| `ch_ids_strerror(st)` | pure | §7 | static message |

### Types and `gid_t`

The API uses `uint32_t` for all IDs (CLAUDE.md). `src/ids.c` must start with
`#define _POSIX_C_SOURCE 200809L` (before any `#include`; with `-std=c23` glibc does not
declare `getgroups`/`gid_t` otherwise) and contain

```c
static_assert(_Generic((gid_t *)nullptr, uint32_t *: true, default: false),
              "gid_t must be uint32_t");
static_assert(_Generic((uid_t *)nullptr, uint32_t *: true, default: false),
              "uid_t must be uint32_t");
```

This holds on Linux amd64 and arm64 (glibc and musl). Because of it, the libc function
`getgroups` has type `ch_ids_getgroups_fn` and is passed directly, and the result buffer is
filled by `getgroups()` without copying or casting element types.

### Calling `getgroups()` (`ch_ids_fetch_groups`)

`getgroups(0, nullptr)` returns the number of supplementary groups;
`getgroups(size, list)` fails with `EINVAL` if the list needs more than `size` entries.
The list can in theory change between the two calls (another thread calling `setgroups`),
so the call is retried:

```
constexpr int FETCH_ATTEMPTS = 8;

validate args (fn, groups, count non-null, else INVALID_ARG; zero outputs that are non-null)
for attempt in 1..FETCH_ATTEMPTS:
    n = fn(0, nullptr)
    if n < 0:   return ERR_SYS           (errno from fn preserved)
    if n == 0:  *groups = nullptr, *count = 0, return OK      // no allocation
    bytes = n * sizeof(uint32_t)         // ckd_mul; overflow -> errno = ENOMEM, ERR_NOMEM
    buf = malloc(bytes)                  // nullptr -> errno = ENOMEM, ERR_NOMEM
    m = fn(n, buf)
    if m >= 0:                           // m <= n; the list may have shrunk, that is fine
        if m == 0: free(buf), *groups = nullptr, *count = 0, return OK
        *count = ch_ids_normalize(buf, (size_t)m); *groups = buf; return OK
    saved = errno; free(buf); errno = saved
    if saved != EINVAL: return ERR_SYS   // e.g. EFAULT; not expected in practice
    // EINVAL: the list grew between the calls -> next attempt
return ERR_SYS                           // errno == EINVAL after the last attempt
```

Rules:
- No upper bound is assumed (the kernel allows up to `NGROUPS_MAX` = 65536); the size
  always comes from the size query. Do not use a fixed-size array (no VLAs either).
- The buffer is not shrunk after deduplication (`realloc` is not needed); only `*count`
  elements are meaningful.
- `errno` must still hold the value from the failing call when `ERR_SYS` is returned
  (save it before `free`). For `ERR_NOMEM`, set `errno = ENOMEM` explicitly.
- A defensive check: if `fn` returns `m > n` (a broken fn), treat it as `EINVAL` and retry.
- `fn` is called only with `(0, nullptr)` or `(n, buf)` with `n > 0`.

`ch_ids_supplementary(&g, &n)` is exactly `ch_ids_fetch_groups(getgroups, &g, &n)`.

### `ch_ids_normalize` (pure)

- Sort ascending with `qsort` and a comparator that returns `(a > b) - (a < b)`
  (never `a - b`: overflows for large IDs such as `4294967294`), then remove adjacent
  duplicates in place. Returns the new count (`≤ count`).
- `count == 0` → returns 0 and does not touch `groups` (which may be `nullptr`).
- Calling `qsort` with `count == 0` or `count == 1` is not needed; skip it.
- Example: `999 27 27 0` → `0 27 999`, returns 3.
- The effective GID is **not** removed: `--supplemental-group-ids` prints it if
  `getgroups()` returns it (SPEC §4.6).

### `ch_ids_group_ids` (pure, F-29)

- Input `suppl` may be raw (unsorted, duplicates, may contain `egid`); it is not modified.
- Algorithm: `total = nsuppl + 1` (`ckd_add`), `bytes = total * sizeof(uint32_t)`
  (`ckd_mul`); overflow or `malloc` failure → `CH_IDS_ERR_NOMEM` (`errno = ENOMEM`).
  `list[0] = egid`; copy `suppl` to `list + 1` (`memcpy` only if `nsuppl > 0`);
  `k = ch_ids_normalize(list + 1, nsuppl)`; remove the (at most one) element equal to
  `egid` from `list[1..1+k)` by shifting the rest left; `*count = 1 + remaining`.
- Output: `count ≥ 1`, `list[0] == egid`, `list[1..]` ascending, unique, `!= egid`.
  Examples: egid 2000, suppl `999 27` → `2000 27 999`; egid 27, suppl `999 27 0 27` →
  `27 0 999`; egid 0, no suppl → `0`.
- `list == nullptr`, `count == nullptr`, or `suppl == nullptr && nsuppl > 0`
  → `CH_IDS_ERR_INVALID_ARG`. On every error `*list = nullptr`, `*count = 0` where non-null.

### `ch_ids_strerror`

Returns a static string, never `nullptr`:

| Status | Text |
|--------|------|
| `CH_IDS_OK` | `success` |
| `CH_IDS_ERR_SYS` | `getgroups failed` |
| `CH_IDS_ERR_NOMEM` | `out of memory` |
| `CH_IDS_ERR_INVALID_ARG` | `invalid argument` |
| other | `unknown error` |

### Memory ownership (N-04)

| Buffer | Allocated by | Freed by |
|--------|--------------|----------|
| `*groups` from `ch_ids_fetch_groups` / `ch_ids_supplementary` | that function (only on `CH_IDS_OK` with `*count > 0`) | caller, `free()` |
| temporary buffer of a failed `getgroups` attempt | `ch_ids_fetch_groups` | `ch_ids_fetch_groups`, before the retry / return |
| `*list` from `ch_ids_group_ids` | `ch_ids_group_ids` (only on `CH_IDS_OK`) | caller, `free()` |

`ch_ids_normalize`, `ch_ids_uid`, `ch_ids_gid`, `ch_ids_strerror` never allocate.
On every error path nothing stays allocated and the out-pointers are `nullptr`, so the caller
may call `free()` on them unconditionally.

### CLI integration (`src/main.c`)

The ID commands use the common two-pass argument scan, command enum, help text and
`finish_output()` of `src/main.c`. A second command of any kind (including the same option
repeated, e.g. `--user-id --user-id`, or `--user-id --help`) gives
`container-helper: <opt2> cannot be combined with <opt1>` on stderr, nothing on stdout,
exit 2 (SPEC §4.6, §7; repetition is SPEC §9 open question, current answer: exit 2).
Unknown option → exit 2. No arguments → usage on stdout, exit 0.

`run_ids(cmd, opt)`:

| Command | Calls | stdout on success |
|---------|-------|-------------------|
| `--user-id` | `ch_ids_uid()` | `printf("%" PRIu32 "\n", uid)` |
| `--group-id` | `ch_ids_gid()` | the GID + `\n` |
| `--supplemental-group-ids` | `ch_ids_supplementary(&groups, &n)` | each `groups[i]` + `\n`; nothing if `n == 0` |
| `--group-ids` | `ch_ids_gid()`, `ch_ids_supplementary(&groups, &n)`, then `ch_ids_group_ids(gid, groups, n, &list, &count)` | each `list[i]` + `\n` (≥ 1 line) |

- `--user-id` and `--group-id` have **no error path** (other than the write error below).
- Errors → **exit 1** (SPEC §4.6, §5.3, §7; data commands, never exit 3). All data is
  collected before the first `printf`, so stdout stays empty on error. Messages on stderr:
  - `CH_IDS_ERR_SYS`: `container-helper: <opt>: getgroups: <strerror(errno)>`
  - `CH_IDS_ERR_NOMEM` (from either call): `container-helper: <opt>: out of memory`
  - anything else (not expected): `container-helper: <opt>: <ch_ids_strerror(st)>`

  Read `errno` immediately after the failing call, before anything else that may change it.
- Always `free(groups)` and `free(list)` before returning (both start as `nullptr`).
- Write errors (SPEC §7): `fflush(stdout) == EOF` → `container-helper: <opt>: write error:
  <strerror(errno)>`, exit 1.

Exit codes summary: 0 success · 1 `getgroups()` failed / out of memory / write error ·
2 unknown option or combined/repeated commands.

### Test plan hints (for `tests/test_ids.c`)

SPEC §8 rows for IDs, mapped to the API:

- **Against the real process:** `ch_ids_uid() == geteuid()`, `ch_ids_gid() == getegid()`;
  `ch_ids_supplementary` returns `CH_IDS_OK` and the same *set* as a direct
  `getgroups()` call (sorted, unique), and `groups == nullptr` iff `count == 0`.
  (The test file needs `#define _POSIX_C_SOURCE 200809L` for `getgroups`.)
- **`ch_ids_normalize`, hand-built lists:** empty (`nullptr`, 0 → 0); one element;
  unsorted with duplicates (`999 27 27 0` → `0 27 999`); all equal; already sorted;
  `4294967294` and `4294967295` together with `0` (order correct, no comparator overflow).
- **`ch_ids_group_ids`, hand-built lists:** no supplementary groups (→ only egid);
  egid also in the list (→ printed once, first); egid smaller / larger than all groups;
  unsorted + duplicate input; `4294967294` as egid and as group; input array unchanged
  afterwards; `nullptr` out-params and `suppl == nullptr` with `nsuppl > 0` →
  `CH_IDS_ERR_INVALID_ARG` with outputs reset.
- **`ch_ids_fetch_groups` with a fake `fn`** (file-static state in the test):
  - size query returns 0 → `OK`, `nullptr`, 0, and `fn` called once;
  - returns a raw list `5 3 5` → `OK`, `3 5`;
  - size query `-1`/`EPERM` → `CH_IDS_ERR_SYS`, `errno == EPERM`, outputs reset;
  - list grows once (first fill returns `-1`/`EINVAL`, second round fits) → `OK`;
  - always `EINVAL` → `CH_IDS_ERR_SYS`, `errno == EINVAL`, after exactly 8 attempts;
  - list shrinks (fill returns fewer than the size query) → `OK` with the shorter list;
  - fill returns `-1`/`EFAULT` → `CH_IDS_ERR_SYS`, `errno == EFAULT`;
  - `fn`, `groups` or `count` `nullptr` → `CH_IDS_ERR_INVALID_ARG`.
- `ch_ids_strerror` for every status and an out-of-range value.
- **Not unit-tested, covered by review only:** the SPEC §7 rows "`getgroups()` fails",
  "out of memory" and "writing to stdout fails" at the CLI level, i.e. that `src/main.c`
  maps `CH_IDS_ERR_SYS` / `CH_IDS_ERR_NOMEM` (and a failing `fflush(stdout)`) to exit 1, a
  message on stderr, and empty stdout. `main.c` has no injection hook for `getgroups` or
  `malloc`, so these paths cannot be triggered from a test. The library side is tested
  (fake `fn` above); the `main.c` side must be checked in code review against
  "CLI integration" (all data collected before the first `printf`, `errno` read right after
  the failing call, `free` on every path). The write-error path can optionally be exercised
  manually with `container-helper --user-id >/dev/full` (expect exit 1, message on stderr).
- Run under valgrind (N-04), including the retry and error paths.
- Docker rows of SPEC §8 (`--user 1000:2000 --group-add …`, comparison with `id -u/-g/-G`)
  belong in `tests/smoke.sh` / manual acceptance, not in the unit test.

## Module `procfs` (shared helpers)

`include/procfs.h`, `src/procfs.c`. Used by every module below; never prints.

- **Fake trees (SPEC §9, testability).** Every function that reads files takes
  `const char *root`: `nullptr` / `""` = the real file system, otherwise a prefix
  (`root` + `/proc/self/status`). `src/main.c` always passes `nullptr`; the CLI has no
  option for it. Tests build trees with `tests/fakefs.h` (mkdtemp + `fake_file()`).
- `ch_status`: `CH_OK`, `CH_ERR_NOENT` (ENOENT/ENOTDIR), `CH_ERR_IO` (errno kept),
  `CH_ERR_FORMAT`, `CH_ERR_RANGE` (64-bit overflow), `CH_ERR_NOMEM`.
- `ch_read_file` reads with `fread` in a growing buffer (procfs reports size 0), cap 16 MiB.
- Number parsers take `(s, len)` and accept only digits (whole string); overflow is
  `CH_ERR_RANGE`, so `--memory-limit` can treat it as "no limit" (SPEC §7).
- `ch_opt_has` matches whole comma-separated items (`errors=remount-ro` ≠ `ro`, SPEC §4.5).
- mountinfo: fields 4 (root), 5 (mount point), 6 (options), then optional fields up to
  `-`, fstype, source, superblock options. `\ooo` escapes are decoded. Malformed lines are
  skipped. `ch_mountinfo_find` returns the **last** entry for a mount point (stacked mounts).

## Module `cgroup` (SPEC §4.1, §4.2 step 1)

`ch_cgroup_find(root, mi, controller)` → `{version, mount, dir}`:

1. `/proc/self/cgroup`: first line whose controller list contains `controller` as a whole
   item (`cpu` ≠ `cpuset`, `cpuacct`) → v1; else the first `0::` line → v2; else version 0.
2. Mount: v1 = first `cgroup` fs with `controller` in its superblock options; v2 = last
   `cgroup2` fs. None → version 0.
3. `dir = mount + (path relative to the mount's root)`: with cgroupns both are `/`;
   without it on v1 both are the host path (`/docker/<id>`), so `dir == mount`.
4. v2 only: if `dir` does not exist, `dir = mount` (path not visible in the container).

`ch_cgroup_read` reads `dir/file`, and `mount/file` if missing (SPEC §4.1/§4.2 v1 rule;
also used for v2 cpuset). `ch_cgroup_walk` visits `dir` → … → `mount` for the v2 "lowest
value up to the mount root" rules; levels without the file are skipped (the real root
cgroup has no `memory.max` / `cpu.max`).

## Module `memory` (SPEC §4.1: F-03 .. F-07)

- `ch_memory_total`: `MemTotal: <n> kB`, `n > 0`, × 1024 (ckd); anything else →
  `CH_ERR_FORMAT` → CLI exit 1 (SPEC §7).
- v2: walk `memory.max`; `max` and values > 64 bits are no limit; a malformed or unreadable
  file → the whole cgroup result is dropped (prints MemTotal, F-07).
- v1: `memory.limit_in_bytes`; a value > MemTotal is "no limit".
- Result: `min(cgroup limit, MemTotal)`. The library prints no diagnostics (SPEC §7 MAY).

## Module `cpu` (SPEC §4.2: F-08 .. F-12)

- `ch_cpu_limit(root, os_cpus, &n)`: `os_cpus` is injected (`ch_cpu_os_count()` =
  `sysconf(_SC_NPROCESSORS_ONLN)` in the CLI) so tests are independent of the machine;
  `os_cpus ≤ 0` → `CH_ERR_IO` → exit 1.
- Quota (`cpu` controller): v2 walks `cpu.max` (`ch_cpu_parse_max`, ceil per level;
  min of ceilings = ceiling of min); v1 `cpu.cfs_quota_us` / `cpu.cfs_period_us`, `-1` = none.
  Period 0, quota 0 or negative (except v1 `-1`) → malformed → that file is ignored.
- cpuset (`cpuset` controller): v2 `cpuset.cpus.effective`; v1 `cpuset.effective_cpus`,
  else `cpuset.cpus`. `ch_cpu_list_count` sums ranges (`0-2,5` → 4); empty or
  descending ranges are malformed.
- Result: `max(1, min(quota, cpuset, os_cpus))`. `cpu.shares` / `cpu.weight` are never read.

## Module `caps` (SPEC §4.3: F-13 .. F-17)

- Name table 0..40 (`CH_CAP_LAST_KNOWN`); `ch_cap_lookup` is ASCII case-insensitive and
  strips one `CAP_` prefix.
- `ch_caps_read(root, "CapEff", &mask)`: hexadecimal, ≤ 64 significant bits.
- CLI: `--cap-<name>` = any argument starting with `--cap-` other than `--caps`. Several
  are allowed together; any other command with them → exit 2. All names are looked up
  before `/proc/self/status` is read; any unknown name → message naming it, exit 2, empty
  stdout. Read errors → exit 3 for `--cap-<name>`, exit 1 for `--caps`. Bits without a
  name are printed as decimal numbers by `--caps`.

## Module `privileged` (SPEC §4.4: F-18 .. F-21)

`ch_privileged(root, &yes, &checks)` computes all five checks (`ch_privileged_checks`, for
tests). Errors (→ exit 3): status unreadable or invalid `CapBnd`, `cap_last_cap` missing,
malformed or > 63, mountinfo unreadable.

- Check 1 uses `CapBnd` (not `CapEff`), so the result does not depend on the user (F-21).
- Check 2: no `Seccomp:` line, or exactly `0`.
- Check 3: `/proc/self/attr/apparmor/current` first; read error (EINVAL: AppArmor not
  active) → pass; missing → `/proc/self/attr/current`; missing / unreadable → pass;
  otherwise the content must be `unconfined`. Reason: on SELinux hosts `attr/current`
  holds an SELinux label (`kernel` on the development host), see SPEC §9.
- Check 4: last mount at `/sys` has `rw` in the per-mount options; no `/sys` mount → fails.
- Check 5: no mount at the seven paths of SPEC §4.4 step 5.

## Module `rootfs` (SPEC §4.5: F-22 .. F-24)

Last mount at `/` in mountinfo; read-only if `ro` is a whole item of field 6 or of the
superblock options. No mount at `/` → `CH_ERR_FORMAT`, mountinfo unreadable → its status;
both → exit 3. Only `/` is looked at, so volumes and tmpfs below it do not matter (F-24).

## CLI exit codes (SPEC §5.3)

| Command | Success | "No" | Error | Write error |
|---------|---------|------|-------|-------------|
| `--memory-limit`, `--cpu-limit`, `--caps` | 0 | — | 1 | 1 |
| `--cap-<name>`, `--privileged`, `--read-only-root` | 0 | 1 | 3 | 3 |
| unknown option, unknown capability, combined commands | | | 2 | |

## Tests

| File | Covers |
|------|--------|
| `tests/test_procfs.c` | parsers, `ch_opt_has`, mountinfo, `ch_read_file` |
| `tests/test_memory.c` | SPEC §8 `--memory-limit` rows against fake trees |
| `tests/test_cpu.c` | SPEC §8 `--cpu-limit` rows against fake trees |
| `tests/test_caps.c` | name table, matching, masks (default / empty / full / bit > 40) |
| `tests/test_privileged.c` | privileged / default / F-20 container, each check alone, errors |
| `tests/test_rootfs.c` | SPEC §8 `--read-only-root` rows against fake mountinfo |
| `tests/smoke.sh` | CLI output and exit codes, combinations, write errors |
| `tests/docker.sh` | SPEC §8 `docker run …` rows (`make docker`) |
