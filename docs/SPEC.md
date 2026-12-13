# Specification: container-helper

> Status: DRAFT · Version: 0.12 · Date: 2026-12-11
>
> This file is the single source of truth for **what** the program must do.
> **How** it does it belongs in the code and in `docs/DESIGN.md` (once needed).

## 1. Purpose

<!-- 2–3 sentences: what problem the program solves and for whom. -->
TODO

## 2. Scope

### In scope
- TODO

### Out of scope (intentionally not addressed)
- TODO

## 3. Users and Usage

<!-- Who runs the program and how, typically. Give concrete invocation examples. -->

```sh
container-helper --help
container-helper <command> [options] [arguments]
container-helper --memory-limit        # e.g. prints 536870912
container-helper --cpu-limit           # e.g. prints 2
container-helper --caps                # prints CHOWN, NET_ADMIN, ... one per line
container-helper --cap-net_admin       # prints "NET_ADMIN yes", exit 0 / 1
container-helper --cap-net_admin --cap-net_raw   # exit 0 only if both are present
container-helper --privileged          # prints yes / no, exit 0 / 1
container-helper --read-only-root      # prints yes / no, exit 0 / 1
container-helper --user-id             # e.g. prints 1000
container-helper --group-id            # e.g. prints 1000
container-helper --supplemental-group-ids   # e.g. prints 27 and 999, one per line
container-helper --group-ids           # e.g. prints 2000, 27 and 999, one per line (like `id -G`)
```

Example in a shell script:

```sh
if container-helper --cap-net_admin --cap-net_raw >/dev/null; then
    ip link set eth0 mtu 1400
fi
```

## 4. Functional Requirements

<!-- Each requirement numbered, testable, one thing per line.
     "MUST" = mandatory, "SHOULD" = desirable, "MAY" = optional. -->

| ID    | Requirement                                                  | Priority |
|-------|--------------------------------------------------------------|----------|
| F-01  | The program MUST print help on `--help` and exit with 0.     | MUST     |
| F-02  | The program MUST print its version on `--version`.           | MUST     |
| F-03  | `--memory-limit` MUST print the memory limit in bytes that applies to the program's own process (see §4.1). | MUST |
| F-04  | `--memory-limit` MUST detect the limit from cgroup v2.       | MUST     |
| F-05  | `--memory-limit` MUST detect the limit from cgroup v1.       | MUST     |
| F-06  | If no cgroup memory limit is set, `--memory-limit` MUST print `MemTotal` from `/proc/meminfo`, converted to bytes. | MUST |
| F-07  | If cgroup information is missing or unreadable, `--memory-limit` MUST fall back to `MemTotal` and exit with 0. | MUST |
| F-08  | `--cpu-limit` MUST print the number of CPUs available to the program's own process, as a whole number (see §4.2). | MUST |
| F-09  | `--cpu-limit` MUST detect the limit from cgroup v2 (`cpu.max`, `cpuset.cpus.effective`). | MUST |
| F-10  | `--cpu-limit` MUST detect the limit from cgroup v1 (`cpu.cfs_quota_us` / `cpu.cfs_period_us`, `cpuset.cpus`). | MUST |
| F-11  | If no cgroup CPU limit is set, `--cpu-limit` MUST print the number of online CPUs in the OS. | MUST |
| F-12  | If cgroup information is missing or unreadable, `--cpu-limit` MUST fall back to the OS CPU count and exit with 0. | MUST |
| F-13  | `--caps` MUST print the effective Linux capabilities of the program's own process (what it can do right now), using the names that `docker container create --cap-add` / `--cap-drop` accept (see §4.3). | MUST |
| F-14  | `--cap-<name>` MUST print whether the capability `<name>` is present, and exit with 0 if it is and 1 if it is not (see §4.3). | MUST |
| F-17  | Several `--cap-<name>` options MAY be given at once; the program MUST then exit with 0 only if **all** of them are present, otherwise 1. | MUST |
| F-18  | `--privileged` MUST detect whether the container was started with `docker container create --privileged` / `docker run --privileged` (see §4.4). | MUST |
| F-19  | `--privileged` MUST print `yes` or `no` and exit with 0 for yes and 1 for no. | MUST |
| F-20  | `--privileged` MUST answer `no` for a container that only has `--cap-add=ALL`, with or without `--security-opt seccomp=unconfined` / `apparmor=unconfined`. | MUST |
| F-21  | The result of `--privileged` MUST NOT depend on the user the process runs as (root or `--user 1000`). | MUST |
| F-22  | `--read-only-root` MUST detect whether the root filesystem (`/`) of the process is mounted read-only, e.g. by `docker run --read-only` (see §4.5). | MUST |
| F-23  | `--read-only-root` MUST print `yes` or `no` and exit with 0 for yes (read-only) and 1 for no (writable). | MUST |
| F-24  | The result of `--read-only-root` MUST depend only on `/` itself, not on volumes or tmpfs mounted below it (`-v`, `--tmpfs`). | MUST |
| F-25  | `--user-id` MUST print the effective user ID (UID) of the program's own process (see §4.6). | MUST |
| F-26  | `--group-id` MUST print the effective group ID (GID) of the program's own process. | MUST |
| F-27  | `--supplemental-group-ids` MUST print the supplementary group IDs of the program's own process, e.g. those added by `docker run --group-add`. | MUST |
| F-28  | IDs MUST be printed as numbers, as seen inside the process's user namespace; no name lookup. | MUST |
| F-29  | `--group-ids` MUST print all groups of the program's own process: the effective GID first, followed by the supplementary GIDs (like `id -G`). | MUST |
| F-15  | `<name>` in `--cap-<name>` MUST be case-insensitive and MUST be accepted with or without the `CAP_` prefix. | MUST |
| F-16  | `--cap-<name>` with an unknown capability name MUST be a usage error (exit 2). | MUST |

### 4.1 `--memory-limit`: Detection Rules

The limit is resolved in this order. The first step that produces a value wins.

1. **Select the cgroup version** from `/proc/self/cgroup`:
   - A line `N:<controllers>:<path>` where `<controllers>` contains `memory`
     → **cgroup v1** (this also covers hybrid mode, where memory is on a v1 hierarchy).
   - Otherwise, a line `0::<path>` → **cgroup v2**.
   - Neither → no cgroup limit, go to step 4.
2. **cgroup v2**
   - Mount point: the `cgroup2` filesystem in `/proc/self/mountinfo` (usually `/sys/fs/cgroup`).
   - Read `<mount>/<path>/memory.max`.
   - Value `max` = no limit; otherwise a decimal number of bytes.
   - The effective limit is the **lowest** `memory.max` found by walking from `<path>`
     up to the mount root (parent cgroups can be stricter than the process's own).
3. **cgroup v1**
   - Mount point: the `cgroup` filesystem with the `memory` option in `/proc/self/mountinfo`
     (usually `/sys/fs/cgroup/memory`).
   - Read `<mount>/<path>/memory.limit_in_bytes`. If the file does not exist at `<path>`
     (common inside containers, where `<path>` is the host path), read it at `<mount>/`.
   - The kernel reports "no limit" as a very large number (about `LONG_MAX` rounded down
     to the page size). Any value greater than `MemTotal` counts as no limit.
4. **Fallback**: `MemTotal` from `/proc/meminfo` (given in kB) × 1024.

The printed value is the smaller of the cgroup limit and `MemTotal`.

### 4.2 `--cpu-limit`: Detection Rules

A cgroup can limit CPUs in two independent ways, and both are taken into account:

- **CPU quota**: CPU time per period, e.g. `docker run --cpus=1.5`.
  Converted to CPUs as `quota / period`, **rounded up** (1.5 → 2).
- **cpuset**: an explicit list of allowed CPUs, e.g. `docker run --cpuset-cpus=0-2`.
  Converted to CPUs as the number of CPUs in the list (`0-2,5` → 4).

Steps:

1. **Select the cgroup version** from `/proc/self/cgroup`, separately for each controller:
   - A line `N:<controllers>:<path>` where `<controllers>` contains `cpu` (quota)
     or `cpuset` (cpuset) → **cgroup v1** for that controller.
   - Otherwise, a line `0::<path>` → **cgroup v2**.
   - Neither → no cgroup limit, go to step 4.
2. **cgroup v2** (mount point: the `cgroup2` filesystem in `/proc/self/mountinfo`)
   - Quota: read `<mount>/<path>/cpu.max`, format `<quota> <period>`.
     `<quota>` = `max` means no quota limit.
   - The effective quota is the **lowest** `quota / period` found by walking from `<path>`
     up to the mount root.
   - cpuset: read `<mount>/<path>/cpuset.cpus.effective` (the kernel already applies
     parent restrictions there).
3. **cgroup v1** (mount points: the `cgroup` filesystems with the `cpu` and `cpuset`
   options in `/proc/self/mountinfo`, usually `/sys/fs/cgroup/cpu,cpuacct` and
   `/sys/fs/cgroup/cpuset`)
   - Quota: read `cpu.cfs_quota_us` and `cpu.cfs_period_us`.
     `cfs_quota_us` = `-1` means no quota limit.
   - cpuset: read `cpuset.effective_cpus`, or `cpuset.cpus` if that file does not exist.
   - As with memory: if the files do not exist at `<mount>/<path>`, read them at `<mount>/`.
4. **OS CPU count**: the number of online CPUs (`sysconf(_SC_NPROCESSORS_ONLN)`).

The printed value is the smallest of: the quota (rounded up), the cpuset count and the
OS CPU count, and is **at least 1**. Limits that are not set are skipped.

Relative weights (`cpu.shares` in v1, `cpu.weight` in v2) are **not** limits and are ignored.

### 4.3 `--caps` and `--cap-<name>`: Capabilities

**Source.** The capability set is read from the `CapEff` line (the *effective set*) in
`/proc/self/status`: a 64-bit hexadecimal mask, where bit *N* = capability number *N*.
The effective set is what the current process can do **right now**; the kernel checks it
on every privileged operation.

How it relates to Docker: `docker container create --cap-add` / `--cap-drop` define the
container's capability set. A process running as **root** (UID 0) gets exactly that set as
its effective set. A process running as a **regular user** (`--user 1000`) normally has an
empty effective set, even with `--cap-add`, unless it gains capabilities in another way
(file capabilities via `setcap`, a setuid-root binary, or ambient capabilities).
This is intended: the program reports what the process can do, not what the container allows.

**Names.** Capabilities use Docker's names: upper case, without the `CAP_` prefix.
Numbers follow `include/uapi/linux/capability.h` in the Linux kernel:

| # | Name | # | Name | # | Name |
|---|------|---|------|---|------|
| 0 | `CHOWN` | 14 | `IPC_LOCK` | 28 | `LEASE` |
| 1 | `DAC_OVERRIDE` | 15 | `IPC_OWNER` | 29 | `AUDIT_WRITE` |
| 2 | `DAC_READ_SEARCH` | 16 | `SYS_MODULE` | 30 | `AUDIT_CONTROL` |
| 3 | `FOWNER` | 17 | `SYS_RAWIO` | 31 | `SETFCAP` |
| 4 | `FSETID` | 18 | `SYS_CHROOT` | 32 | `MAC_OVERRIDE` |
| 5 | `KILL` | 19 | `SYS_PTRACE` | 33 | `MAC_ADMIN` |
| 6 | `SETGID` | 20 | `SYS_PACCT` | 34 | `SYSLOG` |
| 7 | `SETUID` | 21 | `SYS_ADMIN` | 35 | `WAKE_ALARM` |
| 8 | `SETPCAP` | 22 | `SYS_BOOT` | 36 | `BLOCK_SUSPEND` |
| 9 | `LINUX_IMMUTABLE` | 23 | `SYS_NICE` | 37 | `AUDIT_READ` |
| 10 | `NET_BIND_SERVICE` | 24 | `SYS_RESOURCE` | 38 | `PERFMON` |
| 11 | `NET_BROADCAST` | 25 | `SYS_TIME` | 39 | `BPF` |
| 12 | `NET_ADMIN` | 26 | `SYS_TTY_CONFIG` | 40 | `CHECKPOINT_RESTORE` |
| 13 | `NET_RAW` | 27 | `MKNOD` | | |

**`--caps`**
- Prints every capability present in the set, one name per line, ordered by number.
- A set bit with no known name (a newer kernel) is printed as its decimal number, e.g. `41`.
- An empty set prints nothing and exits with 0.

**`--cap-<name>`**
- `<name>` is matched case-insensitively, with or without `CAP_`:
  `--cap-net_admin`, `--cap-NET_ADMIN` and `--cap-cap_net_admin` are equivalent.
- The option can be repeated: `--cap-net_admin --cap-net_raw --cap-sys_time`.
- For each option, in the order given, prints one line: the canonical name (§4.3 table),
  a space, and `yes` if the capability is present, otherwise `no`:
  ```
  NET_ADMIN yes
  NET_RAW yes
  SYS_TIME no
  ```
  A name given more than once is printed each time.
- All names are validated **before** anything is printed: if any name is unknown,
  nothing is printed on stdout and the exit code is 2.
- Exit code: 0 = **all** present, 1 = at least one not present,
  2 = at least one unknown name, 3 = cannot be determined.
- `--cap-<name>` options cannot be combined with other commands (`--caps`, `--cpu-limit`, …):
  that is a usage error (exit 2).

### 4.4 `--privileged`: Detection Rules

Docker does not tell a container whether it is privileged, so the program infers it from
what `--privileged` changes. Compared with a default container, `--privileged`:

| Area | Default container | `--privileged` | Changed by other options too? |
|------|-------------------|----------------|-------------------------------|
| Capability bounding set (`CapBnd`) | 14 default capabilities | **all** capabilities | yes: `--cap-add=ALL` |
| Seccomp (`Seccomp:` in `/proc/self/status`) | `2` (filter) | `0` (disabled) | yes: `--security-opt seccomp=unconfined` |
| AppArmor (`/proc/self/attr/current`) | `docker-default (enforce)` | `unconfined` | yes: `--security-opt apparmor=unconfined` |
| `/sys` mount | read-only (`ro`) | read-write (`rw`) | **no** |
| Masked `/proc` paths (`/proc/kcore`, `/proc/keys`, `/proc/timer_list`, `/proc/scsi`, `/sys/firmware`, …) | covered by extra mounts | not covered | partly: `--security-opt systempaths=unconfined` |
| Read-only `/proc` paths (`/proc/sys`, `/proc/sysrq-trigger`, `/proc/irq`, `/proc/bus`) | separate `ro` mounts | no such mounts | partly: `--security-opt systempaths=unconfined` |

No single signal is enough, so **all** of the following checks must pass for `yes`.
If any check fails, the answer is `no`.

1. **All capabilities in the bounding set.** Every bit from 0 to the value in
   `/proc/sys/kernel/cap_last_cap` is set in `CapBnd` (`/proc/self/status`).
   The bounding set is used here (not `CapEff` as in §4.3), because it describes the
   container, not the user the process runs as (F-21).
2. **Seccomp disabled.** The `Seccomp:` line in `/proc/self/status` is `0`.
   If the line does not exist (kernel without seccomp), this check passes.
3. **No AppArmor confinement.** `/proc/self/attr/current` is `unconfined`.
   If the file does not exist or AppArmor is not enabled on the host, this check passes.
4. **`/sys` is writable.** The mount at `/sys` in `/proc/self/mountinfo` has the `rw` option.
5. **No masked or read-only `/proc` paths.** `/proc/self/mountinfo` contains no separate
   mount at `/proc/kcore`, `/proc/keys`, `/proc/timer_list`, `/proc/sys`,
   `/proc/sysrq-trigger`, `/proc/irq` or `/proc/bus`.

Checks 4 and 5 are what tell `--privileged` apart from `--cap-add=ALL` combined with
`seccomp=unconfined` and `apparmor=unconfined` (F-20).

**Outside a container** (directly on the host) all checks usually pass, so the answer is `yes`.
This is intended: the process has the same unrestricted access as in a privileged container.

**Output and exit codes** follow `--cap-<name>`: prints `yes` or `no`;
exit 0 = privileged, 1 = not privileged, 3 = cannot be determined.
`--privileged` cannot be combined with other commands (exit 2).

### 4.5 `--read-only-root`: Detection Rules

1. Read `/proc/self/mountinfo` and find the mount whose mount point (field 5) is `/`.
   If there are several (mounts stacked on top of each other), the **last** one listed is
   the one the process sees.
2. The root filesystem is read-only if `ro` appears as a whole option either in the
   per-mount options (field 6) or in the superblock options (the last field, after ` - `).
   `ro` must match a whole comma-separated item: `errors=remount-ro` does not count.
3. Otherwise it is writable.

Only `/` is checked. Docker always adds its own writable mounts below `/` (`/dev`, `/dev/shm`,
`/etc/hosts`, `/etc/hostname`, `/etc/resolv.conf`, …), and users add volumes and tmpfs.
These do not change the answer (F-24).

The answer is about how `/` is **mounted**, not whether the current user may write to it:
a non-root user in a writable container still gets `no`.

**Output and exit codes** follow the other checks: prints `yes` or `no`;
exit 0 = read-only, 1 = writable, 3 = cannot be determined.
`--read-only-root` cannot be combined with other commands (exit 2).

### 4.6 `--user-id`, `--group-id`, `--supplemental-group-ids`, `--group-ids`

**Source.** The standard libc (POSIX) calls; no file is read:

| Call | Returns | Used by |
|------|---------|---------|
| `geteuid()` | the **effective** UID | `--user-id` |
| `getegid()` | the **effective** GID | `--group-id`, `--group-ids` |
| `getgroups()` | the supplementary GIDs, as the kernel keeps them for the process (the same list as the `Groups:` line in `/proc/self/status`) | `--supplemental-group-ids`, `--group-ids` |

`geteuid()` and `getegid()` cannot fail. `getgroups()` can, in principle; that is the only
error these commands have.

**Effective IDs** are used because they decide what the process may do right now
(the same reason as `CapEff` in §4.3). In a normal container the real and effective IDs are the same.

**Relation to Docker:**

| `docker run` option | `--user-id` | `--group-id` | `--supplemental-group-ids` |
|---------------------|-------------|--------------|----------------------------|
| (none, image runs as root) | `0` | `0` | as set by the image's `/etc/group` for root, often empty |
| `--user 1000` | `1000` | the user's group from the image's `/etc/passwd`, or `0` if the user is not there | from the image's `/etc/group` for that user |
| `--user 1000:2000` | `1000` | `2000` | as above |
| `--group-add 27 --group-add 999` | unchanged | unchanged | contains `27` and `999` |

The program does not try to explain where a group came from; it prints what the kernel reports.

**IDs and user namespaces.** IDs are printed as the process sees them in its own user
namespace (rootless Docker, `--userns-remap`): `0` inside such a container stays `0`,
even if it maps to another UID on the host.

**Output**
- `--user-id`, `--group-id`: one line, a non-negative decimal integer, followed by `\n`.
- `--supplemental-group-ids`: one GID per line, ascending, without duplicates.
  The primary group from `--group-id` is printed only if `getgroups()` also returns it.
  No supplementary groups → prints nothing and exits with 0.
- `--group-ids`: all groups the process belongs to, one GID per line:
  1. the effective GID (the same value as `--group-id`), always first;
  2. then the supplementary GIDs, ascending, without duplicates and without repeating
     the effective GID.

  It always prints at least one line. Example for
  `docker run --user 1000:2000 --group-add 999 --group-add 27`:
  ```
  2000
  27
  999
  ```
- Exit codes: 0 = success, 1 = cannot be determined (`getgroups()` failed).
- Each of these commands cannot be combined with other commands (exit 2).

## 5. Interface

### 5.1 Command Line

| Option / command | Description | Example |
|------------------|-------------|---------|
| `--help`         | show help   | `container-helper --help` |
| `--version`      | show version| `container-helper --version` |
| `--memory-limit` | print the effective memory limit in bytes | `container-helper --memory-limit` |
| `--cpu-limit`    | print the effective number of CPUs | `container-helper --cpu-limit` |
| `--caps`         | list the process's capabilities | `container-helper --caps` |
| `--cap-<name>`   | check one or more capabilities (yes/no + exit code), repeatable | `container-helper --cap-sys_admin --cap-net_raw` |
| `--privileged`   | check whether the container runs with `--privileged` (yes/no + exit code) | `container-helper --privileged` |
| `--read-only-root` | check whether `/` is mounted read-only (yes/no + exit code) | `container-helper --read-only-root` |
| `--user-id`      | print the effective UID | `container-helper --user-id` |
| `--group-id`     | print the effective GID | `container-helper --group-id` |
| `--supplemental-group-ids` | print the supplementary GIDs, one per line | `container-helper --supplemental-group-ids` |
| `--group-ids`    | print all GIDs (effective first, then supplementary), one per line | `container-helper --group-ids` |

### 5.2 Inputs and Outputs
- Input: TODO (files, stdin, environment variables, format)
  - `--memory-limit` reads `/proc/self/cgroup`, `/proc/self/mountinfo`,
    the cgroup files from §4.1 and `/proc/meminfo`. It writes nothing.
  - `--cpu-limit` reads `/proc/self/cgroup`, `/proc/self/mountinfo` and the cgroup
    files from §4.2, and asks the OS for the online CPU count. It writes nothing.
  - `--caps` and `--cap-<name>` read `/proc/self/status`. They write nothing.
  - `--privileged` reads `/proc/self/status`, `/proc/sys/kernel/cap_last_cap`,
    `/proc/self/attr/current` and `/proc/self/mountinfo`. It writes nothing.
  - `--read-only-root` reads `/proc/self/mountinfo`. It writes nothing (it does not try a test write).
  - `--user-id`, `--group-id`, `--supplemental-group-ids` and `--group-ids` call `geteuid()`,
    `getegid()` and `getgroups()` (§4.6). They read no files and write nothing.
- Output: stdout = data, stderr = errors and diagnostics.
  - `--memory-limit` prints one line: an unsigned decimal integer (bytes),
    no units or thousands separators, followed by `\n`. Example: `536870912`.
  - `--cpu-limit` prints one line: a positive decimal integer (CPUs),
    followed by `\n`. Example: `2`.
  - `--caps` prints zero or more lines, each one capability name (§4.3) followed by `\n`.
  - `--cap-<name>` prints one line per option given: `<NAME> yes` or `<NAME> no`,
    followed by `\n` (e.g. `NET_ADMIN yes`).
  - `--privileged` prints one line: `yes` or `no`, followed by `\n`.
  - `--read-only-root` prints one line: `yes` or `no`, followed by `\n`.
  - `--user-id` and `--group-id` print one line: a decimal integer, followed by `\n`. Example: `1000`.
  - `--supplemental-group-ids` prints zero or more lines, each one decimal GID followed by `\n`.
  - `--group-ids` prints one or more lines, each one decimal GID followed by `\n`.

### 5.3 Exit Codes

| Code | Meaning |
|------|---------|
| 0    | success |
| 1    | general error |
| 2    | usage error (invalid arguments) |
| 3    | checks (`--cap-<name>`, `--privileged`, `--read-only-root`) only: the answer cannot be determined (see below) |

`--cap-<name>`, `--privileged` and `--read-only-root` are checks: their exit code 1 means "no", **not** an error.
Errors they encounter therefore use exit code 3, so a script can tell them apart.

## 6. Non-Functional Requirements

| ID    | Requirement |
|-------|-------------|
| N-01  | Language: **C23**, compiles with `-std=c23 -pedantic` with no warnings. |
| N-02  | libc + libm dynamically linked. Other statically linked. |
| N-03  | Target platforms: Linux amd64, Linux arm64. |
| N-04  | No memory leaks (verified with `valgrind`). |

## 7. Error Handling

<!-- What happens when… (missing file, out of memory, malformed input…) -->

| Situation | Program behavior |
|-----------|------------------|
| Unknown option | error message on stderr, exit code 2 |
| `--memory-limit`: no cgroup or no memory controller | print `MemTotal`, exit 0 |
| `--memory-limit`: cgroup file missing, unreadable or malformed | print `MemTotal`, exit 0; MAY print a diagnostic to stderr |
| `--memory-limit`: `/proc/meminfo` missing or has no valid `MemTotal` | error message on stderr, nothing on stdout, exit 1 |
| `--memory-limit`: value does not fit into 64 bits | treat it as no limit |
| `--cpu-limit`: no cgroup or no `cpu` / `cpuset` controller | print the OS CPU count, exit 0 |
| `--cpu-limit`: cgroup file missing, unreadable or malformed | ignore that limit (quota or cpuset) and use the others; MAY print a diagnostic to stderr |
| `--cpu-limit`: `period` is 0 or `quota` is 0 or negative (other than `-1`) | treat as malformed |
| `--cpu-limit`: OS CPU count is unavailable (≤ 0) | error message on stderr, nothing on stdout, exit 1 |
| `--caps`: `/proc/self/status` missing, unreadable or without a valid `CapEff` line | error message on stderr, nothing on stdout, exit 1 |
| `--cap-<name>`: unknown capability name (any of several) | error message on stderr naming it, nothing on stdout, exit 2 |
| `--cap-<name>` combined with another command | error message on stderr, nothing on stdout, exit 2 |
| `--privileged`: `/proc/self/status` without a valid `CapBnd` line, or `/proc/sys/kernel/cap_last_cap` or `/proc/self/mountinfo` missing or unreadable | error message on stderr, nothing on stdout, exit 3 |
| `--privileged`: `/proc/self/attr/current` or the `Seccomp:` line missing | that check passes (see §4.4) |
| `--privileged` combined with another command | error message on stderr, nothing on stdout, exit 2 |
| `--read-only-root`: `/proc/self/mountinfo` missing, unreadable, or without a mount at `/` | error message on stderr, nothing on stdout, exit 3 |
| `--read-only-root` combined with another command | error message on stderr, nothing on stdout, exit 2 |
| `--supplemental-group-ids` / `--group-ids`: `getgroups()` fails | error message on stderr, nothing on stdout, exit 1 |
| `--supplemental-group-ids` / `--group-ids`: out of memory | error message on stderr, nothing on stdout, exit 1 |
| `--user-id` / `--group-id` / `--supplemental-group-ids` / `--group-ids`: writing to stdout fails | error message on stderr, exit 1 |
| `--user-id` / `--group-id` / `--supplemental-group-ids` / `--group-ids` combined with another command | error message on stderr, nothing on stdout, exit 2 |
| `--cap-<name>`: `/proc/self/status` missing, unreadable or without a valid `CapEff` line | error message on stderr, nothing on stdout, exit 3 |
| TODO | TODO |

## 8. Acceptance Criteria

<!-- How we know it is done. Ideally directly convertible into tests in tests/. -->
- [ ] `make` succeeds with no warnings.
- [ ] `make test` passes.
- [ ] All MUST-priority requirements are met.
- [ ] `--memory-limit` has tests for: cgroup v2 with a limit, v2 `max`, v2 with a stricter
      parent, v1 with a limit, v1 "unlimited", hybrid mode, no cgroup, and invalid
      `/proc/meminfo`, each running against a fake file tree.
- [ ] `docker run --memory=512m … container-helper --memory-limit` prints `536870912`
      on a cgroup v1 host and on a cgroup v2 host.
- [ ] Without `--memory`, it prints the host's `MemTotal` in bytes.
- [ ] `--cpu-limit` has tests for: v2 quota (`150000 100000` → 2), v2 `max`, v2 with a stricter
      parent, v2 cpuset, v1 quota, v1 `-1`, v1 cpuset, quota and cpuset together (smaller wins),
      quota below one CPU (→ 1), no cgroup, and malformed files, each against a fake file tree.
- [ ] `docker run --cpus=1.5 … container-helper --cpu-limit` prints `2`,
      and `docker run --cpuset-cpus=0 …` prints `1`, on a cgroup v1 host and on a cgroup v2 host.
- [ ] Without `--cpus` / `--cpuset-cpus`, it prints the same number as `getconf _NPROCESSORS_ONLN` on the host.
- [ ] `--caps` and `--cap-<name>` have tests for: Docker's default set, an empty set, a full set,
      an unknown bit above 40, every name in the §4.3 table, name matching (upper/lower case,
      with/without `CAP_`), an unknown name (exit 2), and a missing or malformed `CapEff` (exit 3).
- [ ] Several `--cap-<name>` at once have tests for: all present (exit 0), one missing (exit 1,
      every line still printed), one unknown among valid names (exit 2, nothing on stdout),
      a repeated name, and combination with `--caps` (exit 2).
- [ ] In a default `docker run` container running as root, `--caps` prints exactly Docker's default 14 capabilities:
      `CHOWN`, `DAC_OVERRIDE`, `FOWNER`, `FSETID`, `KILL`, `SETGID`, `SETUID`, `SETPCAP`,
      `NET_BIND_SERVICE`, `NET_RAW`, `SYS_CHROOT`, `MKNOD`, `AUDIT_WRITE`, `SETFCAP`.
- [ ] As root with `--cap-add=NET_ADMIN`, `--cap-net_admin` prints `NET_ADMIN yes` and exits 0;
      without it, it prints `NET_ADMIN no` and exits 1.
- [ ] As root with `--cap-add=NET_ADMIN`, `--cap-net_admin --cap-net_raw` exits 0, and
      `--cap-net_admin --cap-sys_admin` prints `NET_ADMIN yes`, `SYS_ADMIN no` and exits 1.
- [ ] As root with `--cap-drop=ALL`, `--caps` prints nothing, and with `--cap-add=ALL` it prints
      every capability the host kernel supports.
- [ ] As a regular user (`--user 1000`), `--caps` prints nothing and `--cap-net_admin` prints `NET_ADMIN no`
      and exits 1, even with `--cap-add=NET_ADMIN`.
- [ ] As a regular user, after `setcap cap_net_admin+ep` on the binary (and `--cap-add=NET_ADMIN`),
      `--cap-net_admin` prints `NET_ADMIN yes` and exits 0.
- [ ] `--privileged` has tests for: a privileged container, a default container, and each of the
      five checks in §4.4 failing on its own, plus a missing AppArmor file, a missing `Seccomp:`
      line, and a missing `cap_last_cap` (exit 3), each against a fake file tree.
- [ ] `docker run --privileged … container-helper --privileged` prints `yes` and exits 0,
      as root and with `--user 1000`.
- [ ] A default `docker run` prints `no` and exits 1.
- [ ] `docker run --cap-add=ALL --security-opt seccomp=unconfined --security-opt apparmor=unconfined`
      prints `no` and exits 1.
- [ ] `--read-only-root` has tests for: `/` with `ro` in the mount options, `/` with `ro` only in the
      superblock options, a writable `/`, several stacked mounts at `/` (the last one wins),
      `errors=remount-ro` on a writable `/` (→ `no`), a read-only volume below a writable `/` (→ `no`),
      and a missing mount at `/` (exit 3), each against a fake `mountinfo`.
- [ ] `docker run --read-only … container-helper --read-only-root` prints `yes` and exits 0,
      also with `--tmpfs /tmp` and with `-v /host:/data`.
- [ ] A default `docker run` prints `no` and exits 1, as root and with `--user 1000`.
- [ ] `--user-id`, `--group-id` and `--supplemental-group-ids` have tests that compare the output
      with `geteuid()`, `getegid()` and `getgroups()` of the test process, and tests of turning a
      supplementary list into the output, against hand-built lists: an empty list, several groups
      in unsorted order and with duplicates (→ sorted, unique), and the largest ID (`4294967294`).
- [ ] With real and effective IDs that differ (e.g. a setuid binary), the effective one is printed.
- [ ] `docker run --user 1000:2000 --group-add 27 --group-add 999 …` prints `1000`, `2000`,
      and the lines `27` and `999`.
- [ ] A default `docker run` (root) prints `0` for `--user-id` and `--group-id`.
- [ ] In the same container, the output matches `id -u` and `id -g`, and every GID from
      `--supplemental-group-ids` appears in `id -G` (which also lists the primary group).
- [ ] `--group-ids` has tests for: no supplementary groups (→ only the effective GID), the effective
      GID also returned by `getgroups()` (→ printed once, first), and unsorted and duplicate
      supplementary groups, against hand-built lists.
- [ ] `docker run --user 1000:2000 --group-add 999 --group-add 27 …` prints `2000`, `27`, `999`.
- [ ] In the same container, `--group-ids` prints the same set of GIDs as `id -G`, with the same first one.
- [ ] TODO

## 9. Open Questions

- Testability: how should tests redirect `/proc` and `/sys/fs/cgroup` to a fake tree?
  For example an environment variable (`CONTAINER_HELPER_ROOT`), or only an internal
  API parameter that is not exposed in the CLI?
  *Current implementation:* an internal `root` parameter of the library functions
  (`include/procfs.h`), not exposed in the CLI; see DESIGN.md "Module procfs".
- Should `--memory-limit` also report where the value came from (`cgroup2`, `cgroup1`,
  `meminfo`), for example with `--verbose` on stderr?
- `--cpu-limit` rounds the quota up to a whole number. Is a fractional output also needed
  (e.g. `--cpu-limit --exact` → `1.5`)?
- Should `--cpu-limit` also respect the process's CPU affinity (`sched_getaffinity`,
  as `nproc` does), not only the cgroup cpuset?
- Should there be a switch for the bounding set (`CapBnd`, "what the container allows"),
  e.g. `--caps --bounding`, for processes that do not run as root?
- Is an "any of" mode needed too (exit 0 if at least one of several capabilities is present)?
- `--privileged` check 3: on hosts with SELinux (or another LSM) and no AppArmor,
  `/proc/self/attr/current` holds that LSM's label (e.g. `kernel`), not `unconfined`, so a
  literal reading of §4.4 would always answer `no`. *Current implementation:* read
  `/proc/self/attr/apparmor/current` first (Linux ≥ 5.8); if it cannot be read, AppArmor is
  not active and the check passes; only if it does not exist fall back to
  `/proc/self/attr/current`. Should §4.4 and §5.2 say so?
- `--privileged` check 2: what if the `Seccomp:` line exists but is not a number?
  *Current implementation:* only `0` passes.
- `--cpu-limit`: in a cgroup v2 walk, a malformed `cpu.max` at one level is ignored and the
  other levels still count (§7 "ignore that limit"). Is that the intended reading?
- `--memory-limit`/`--cpu-limit` v2: if `<mount>/<path>` does not exist (no cgroup namespace),
  the files are read at `<mount>/`, as §4.1/§4.2 say for v1. Should §4.1/§4.2 say so for v2?
- `--privileged`: should SELinux be checked too (the `spc_t` label on SELinux hosts, e.g. Fedora/RHEL)?
- `--privileged`: should it explain which checks passed and failed, e.g. with `--verbose` on stderr?
- `--privileged`: should "running on the host, not in a container" be reported differently from
  "privileged container"? Detecting a container reliably is a separate feature.
- `--privileged`: should it also check that `/dev` contains host devices (e.g. `/dev/mem`)?
- `--read-only-root`: is a check of any path useful too (e.g. `--read-only /data`)?
- `--read-only-root`: should it list the writable mounts below `/` (where the program
  can still write when `/` is read-only)?
- IDs: should names be supported too (e.g. `--user-name` from `/etc/passwd`)? Docker's
  `--user` accepts names, but a name lookup needs the image's `/etc/passwd`.
- IDs: should the real UID/GID be available too (e.g. `--user-id --real`)?
- IDs: is the same option given twice (`--user-id --user-id`) a usage error (exit 2) like
  combining different commands? DESIGN.md currently: yes.
- Should several data commands be allowed at once (e.g. `--user-id --group-id` printing
  `key=value` lines), instead of exit 2?
- Should `--cap-all` exist (present = all known capabilities are in the set)?
- Should human-readable units be supported (e.g. `--memory-limit --human` → `512M`)?
- Should cgroup v1 also take the lowest limit across parent cgroups, as v2 does?
- TODO

## 10. Change History

| Version | Date       | Change |
|---------|------------|--------|
| 0.1     | 2026-12-08 | Initial template draft |
| 0.2     | 2026-12-08 | Added `--memory-limit` (F-03 to F-07, §4.1) |
| 0.3     | 2026-12-08 | Added `--cpu-limit` (F-08 to F-12, §4.2) |
| 0.4     | 2026-12-08 | Added `--caps` and `--cap-<name>` (F-13 to F-16, §4.3), exit code 3 |
| 0.5     | 2026-12-08 | Capabilities read from the effective set (`CapEff`) instead of `CapBnd`; C23 |
| 0.6     | 2026-12-08 | Several `--cap-<name>` at once, exit 0 only if all present (F-17); output `<NAME> yes/no` |
| 0.7     | 2026-12-08 | Added `--privileged` (F-18 to F-21, §4.4) |
| 0.8     | 2026-12-08 | Added `--read-only-root` (F-22 to F-24, §4.5) |
| 0.9     | 2026-12-08 | Added `--user-id`, `--group-id`, `--supplemental-group-ids` (F-25 to F-28, §4.6) |
| 0.10    | 2026-12-08 | Added `--group-ids` (F-29, §4.6) |
| 0.11    | 2026-12-11 | IDs (§4.6) come from `geteuid()`, `getegid()`, `getgroups()` instead of `/proc/self/status` |
| 0.12    | 2026-12-11 | §7: out-of-memory and stdout write-error rows for the ID commands (§4.6) |
