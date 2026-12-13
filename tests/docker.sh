#!/bin/sh
# Docker acceptance tests: the `docker run ...` rows of SPEC.md §8.
# Usage: tests/docker.sh [path/to/container-helper] [image]
# The binary is bind-mounted into the image, so the image needs a compatible libc
# (default: debian:stable-slim). Run once on a cgroup v1 host and once on a cgroup v2 host.
set -u

BIN=$(realpath "${1:-bin/container-helper}")
IMAGE=${2:-debian:stable-slim}
fail=0

ok()  { printf 'ok   %s\n' "$1"; }
bad() { printf 'FAIL %s\n' "$1" >&2; fail=1; }

command -v docker >/dev/null 2>&1 || { echo "SKIP docker not found"; exit 0; }
[ -x "$BIN" ] || { echo "binary not found: $BIN" >&2; exit 1; }

# run <docker options...> -- <container-helper args...>: prints stdout, then "exit=<code>"
run() {
    opts=""
    while [ "$#" -gt 0 ] && [ "$1" != "--" ]; do opts="$opts $1"; shift; done
    shift
    # shellcheck disable=SC2086
    out=$(docker run --rm -v "$BIN:/ch:ro" --entrypoint /ch $opts "$IMAGE" "$@" 2>/dev/null)
    printf '%s\nexit=%s' "$out" "$?"
}

# expect "<stdout lines joined by spaces> exit=<code>" <description> <docker opts> -- <args>
expect() {
    want=$1; desc=$2; shift 2
    got=$(run "$@" | tr '\n' ' ')
    if [ "$got" = "$want" ]; then ok "$desc"; else bad "$desc (got '$got', expected '$want')"; fi
}

echo "cgroup version on this host: $(docker info --format '{{.CgroupVersion}}' 2>/dev/null)"

# §4.1
expect "536870912 exit=0" "--memory=512m --memory-limit" --memory=512m -- --memory-limit
memtotal=$(awk '/^MemTotal:/ {print $2 * 1024}' /proc/meminfo)
expect "$memtotal exit=0" "--memory-limit without --memory is MemTotal" -- --memory-limit

# §4.2
expect "2 exit=0" "--cpus=1.5 --cpu-limit" --cpus=1.5 -- --cpu-limit
expect "1 exit=0" "--cpuset-cpus=0 --cpu-limit" --cpuset-cpus=0 -- --cpu-limit
expect "$(getconf _NPROCESSORS_ONLN) exit=0" "--cpu-limit without limits" -- --cpu-limit

# §4.3
expect "CHOWN DAC_OVERRIDE FOWNER FSETID KILL SETGID SETUID SETPCAP NET_BIND_SERVICE NET_RAW SYS_CHROOT MKNOD AUDIT_WRITE SETFCAP exit=0" \
    "default --caps" -- --caps
expect "NET_ADMIN yes exit=0" "--cap-add=NET_ADMIN --cap-net_admin" --cap-add=NET_ADMIN -- --cap-net_admin
expect "NET_ADMIN no exit=1" "--cap-net_admin without --cap-add" -- --cap-net_admin
expect "NET_ADMIN yes NET_RAW yes exit=0" "--cap-net_admin --cap-net_raw" \
    --cap-add=NET_ADMIN -- --cap-net_admin --cap-net_raw
expect "NET_ADMIN yes SYS_ADMIN no exit=1" "--cap-net_admin --cap-sys_admin" \
    --cap-add=NET_ADMIN -- --cap-net_admin --cap-sys_admin
expect " exit=0" "--cap-drop=ALL --caps prints nothing" --cap-drop=ALL -- --caps
last=$(cat /proc/sys/kernel/cap_last_cap)
n=$(run --cap-add=ALL -- --caps | grep -vc '^exit=')
[ "$n" -eq $((last + 1)) ] && ok "--cap-add=ALL --caps prints $n" || bad "--cap-add=ALL --caps printed $n, expected $((last + 1))"
expect " exit=0" "--user 1000 --caps prints nothing" --user 1000 --cap-add=NET_ADMIN -- --caps
expect "NET_ADMIN no exit=1" "--user 1000 --cap-add=NET_ADMIN --cap-net_admin" \
    --user 1000 --cap-add=NET_ADMIN -- --cap-net_admin

# §4.4
expect "yes exit=0" "--privileged as root" --privileged -- --privileged
expect "yes exit=0" "--privileged as --user 1000" --privileged --user 1000 -- --privileged
expect "no exit=1" "default container is not privileged" -- --privileged
expect "no exit=1" "--cap-add=ALL + unconfined is not privileged (F-20)" \
    --cap-add=ALL --security-opt seccomp=unconfined --security-opt apparmor=unconfined -- --privileged

# §4.5
expect "yes exit=0" "--read-only" --read-only -- --read-only-root
expect "yes exit=0" "--read-only --tmpfs /tmp -v /tmp:/data" \
    --read-only --tmpfs /tmp -v /tmp:/data -- --read-only-root
expect "no exit=1" "default --read-only-root" -- --read-only-root
expect "no exit=1" "default --read-only-root as --user 1000" --user 1000 -- --read-only-root

# §4.6
expect "1000 exit=0" "--user 1000:2000 --user-id" --user 1000:2000 -- --user-id
expect "2000 exit=0" "--user 1000:2000 --group-id" --user 1000:2000 -- --group-id
# Docker also puts the primary GID (2000) into getgroups(); SPEC §4.6 prints it then.
expect "27 999 2000 exit=0" "--group-add --supplemental-group-ids" \
    --user 1000:2000 --group-add 27 --group-add 999 -- --supplemental-group-ids
expect "2000 27 999 exit=0" "--group-ids" --user 1000:2000 --group-add 999 --group-add 27 -- --group-ids
expect "0 exit=0" "default --user-id" -- --user-id
expect "0 exit=0" "default --group-id" -- --group-id

[ "$fail" -eq 0 ] && echo "DOCKER OK" || echo "DOCKER FAILED" >&2
exit "$fail"
