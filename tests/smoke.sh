#!/bin/sh
# Smoke tests for the built binary: runs it end to end and checks output and exit codes.
# Usage: tests/smoke.sh [path/to/container-helper]
set -u

BIN=${1:-bin/container-helper}
fail=0

ok()  { printf 'ok   %s\n' "$1"; }
bad() { printf 'FAIL %s\n' "$1" >&2; fail=1; }

# expect_exit <code> <description> <args...>
expect_exit() {
    want=$1; desc=$2; shift 2
    "$BIN" "$@" >/dev/null 2>&1
    got=$?
    if [ "$got" -eq "$want" ]; then ok "$desc"; else bad "$desc (exit $got, expected $want)"; fi
}

# expect_out <expected stdout> <description> <args...>
expect_out() {
    want=$1; desc=$2; shift 2
    got=$("$BIN" "$@" 2>/dev/null)
    if [ "$got" = "$want" ]; then ok "$desc"; else bad "$desc (got '$got', expected '$want')"; fi
}

[ -x "$BIN" ] || { echo "binary not found: $BIN" >&2; exit 1; }

# F-01, F-02
expect_exit 0 "--help exits 0" --help
"$BIN" --help | grep -q -- '--version' && ok "--help lists options" || bad "--help lists options"
"$BIN" --version | grep -Eq '^container-helper [0-9]+\.[0-9]+\.[0-9]+' \
    && ok "--version format" || bad "--version format"

# §5.3: unknown option is a usage error
expect_exit 2 "unknown option exits 2" --no-such-option

# UID / GID commands against id(1)
expect_out "$(id -u)" "--user-id matches id -u" --user-id
expect_out "$(id -g)" "--group-id matches id -g" --group-id

# F-29, §8: --group-ids is like id -G (egid first, then ascending unique)
gids=$("$BIN" --group-ids 2>/dev/null)
first=$(printf '%s\n' "$gids" | head -n 1)
[ "$first" = "$(id -g)" ] && ok "--group-ids first line is id -g" || bad "--group-ids first line ($first)"
a=$(printf '%s\n' "$gids" | sort -n)
b=$(id -G | tr ' ' '\n' | sort -n)
[ "$a" = "$b" ] && ok "--group-ids set equals id -G" || bad "--group-ids set differs from id -G"
[ "$(printf '%s\n' "$gids" | sort -n | uniq -d | wc -l)" -eq 0 ] \
    && ok "--group-ids has no duplicates" || bad "--group-ids has duplicates"

# F-27: --supplemental-group-ids lines are in id -G, ascending and unique
sup=$("$BIN" --supplemental-group-ids 2>/dev/null)
idG=$(id -G | tr ' ' '\n')
sup_ok=1
for g in $sup; do
    printf '%s\n' "$idG" | grep -qx -- "$g" || sup_ok=0
done
[ "$sup_ok" -eq 1 ] && ok "--supplemental-group-ids all in id -G" || bad "--supplemental-group-ids not in id -G"
if [ -n "$sup" ]; then
    [ "$sup" = "$(printf '%s\n' "$sup" | sort -n -u)" ] \
        && ok "--supplemental-group-ids ascending and unique" || bad "--supplemental-group-ids order/duplicates"
else
    ok "--supplemental-group-ids empty (no supplementary groups)"
fi

# §5.3: conflicting/extra options exit 2, stdout empty, stderr non-empty
expect_usage() {
    desc=$1; shift
    out=$("$BIN" "$@" 2>"$ERRF")
    code=$?
    if [ "$code" -eq 2 ] && [ -z "$out" ] && [ -s "$ERRF" ]; then ok "$desc"
    else bad "$desc (exit $code, stdout '$out', stderr bytes $(wc -c <"$ERRF"))"; fi
}
ERRF=$(mktemp) || exit 1
trap 'rm -f "$ERRF"' EXIT
expect_usage "--user-id --group-id exits 2" --user-id --group-id
expect_usage "--user-id --user-id exits 2" --user-id --user-id
expect_usage "--group-ids --help exits 2" --group-ids --help

# §8: real != effective IDs, supplementary order (needs root and setpriv)
if [ "$(id -u)" -eq 0 ] && command -v setpriv >/dev/null 2>&1; then
    got=$(setpriv --reuid=1000 --regid=2000 --groups=999,27 "$BIN" --group-ids 2>/dev/null | tr '\n' ' ')
    [ "$got" = "2000 27 999 " ] && ok "setpriv --group-ids prints 2000 27 999" || bad "setpriv --group-ids got '$got'"
    got=$(setpriv --ruid=0 --euid=1000 --rgid=0 --egid=2000 --clear-groups "$BIN" --user-id 2>/dev/null)
    [ "$got" = "1000" ] && ok "--user-id uses effective UID" || bad "--user-id with ruid!=euid got '$got'"
    got=$(setpriv --ruid=0 --euid=1000 --rgid=0 --egid=2000 --clear-groups "$BIN" --group-id 2>/dev/null)
    [ "$got" = "2000" ] && ok "--group-id uses effective GID" || bad "--group-id with rgid!=egid got '$got'"
else
    echo "SKIP setpriv tests (need root and setpriv)"
fi

# N-02: only libc and libm may be linked dynamically
if command -v ldd >/dev/null 2>&1; then
    extra=$(ldd "$BIN" | awk '{print $1}' \
        | grep -Ev '^(linux-vdso\.so|linux-gate\.so|/?.*ld-linux.*\.so|libc\.so|libm\.so)' || true)
    if [ -z "$extra" ]; then ok "N-02 dynamic deps are libc/libm only"; else bad "N-02 unexpected dynamic deps: $extra"; fi
fi

[ "$fail" -eq 0 ] && echo "SMOKE OK" || echo "SMOKE FAILED" >&2
exit "$fail"
