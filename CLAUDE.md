# CLAUDE.md

Guidance for Claude Code when working in this repository.

## Project

`container-helper` is a command-line tool written in **C23** (ISO/IEC 9899:2024).
The requirements live in [docs/SPEC.md](docs/SPEC.md) — read it before implementing anything,
and reference requirement IDs (`F-xx`, `N-xx`) in commits and tests.

## Layout

```
docs/SPEC.md   specification (what the program must do)
include/       public headers (.h)
src/           sources (.c); main.c is the entry point and only handles CLI parsing
tests/         tests; every tests/test_*.c is a standalone program
Makefile       build
bin/           build output, git-ignored: container-helper, obj/*.o, test/test_*
```

## Commands

```sh
make          # build ./bin/container-helper
make test     # build and run all tests
make smoke    # run tests/smoke.sh against the built binary
make docker   # SPEC §8 `docker run` checks (tests/docker.sh; IMAGE=debian:stable-slim)
make clean    # remove build artifacts
```

CPU baseline: `-march=x86-64-v2` on amd64, `-march=armv8.2-a` on arm64, chosen from
`$(CC) -dumpmachine` (works for cross compilers); override with `make MARCH=...`.

## C23 Rules

- Code must compile with `-std=c23 -pedantic -Wall -Wextra -Werror` (GCC ≥ 14 or Clang ≥ 18)
  with no warnings, on Linux amd64 and arm64.
- Use C23 features where they help: `nullptr` instead of `NULL`, `bool`/`true`/`false`
  (keywords, no header needed), `constexpr` for constants, `[[nodiscard]]`, `[[maybe_unused]]`,
  `static_assert`, `typeof`, and `<stdckdint.h>` for overflow-checked arithmetic.
- Use fixed-width types from `<stdint.h>` (`uint64_t` for byte counts and capability masks).
- Declare variables where they are first used; `//` comments are fine.
- No variable-length arrays.
- Dependencies (SPEC.md N-02): libc and libm are linked dynamically; anything else must be
  linked statically. libc includes POSIX/Linux APIs (`sysconf`, `sched_getaffinity`, …).

## Conventions

- Public functions are prefixed with `ch_`; file-local functions are `static`.
- Header guards use the form `CONTAINER_HELPER_<NAME>_H`.
- Data goes to stdout; errors and diagnostics go to stderr.
- Exit codes follow SPEC.md §5.3 (0 success, 1 error, 2 usage error,
  3 = `--cap-<name>` cannot determine the answer; there 1 means "not present").
- Every `malloc` has a matching `free`; check all allocation and I/O return values.

## Workflow

1. Pick a requirement from SPEC.md.
2. Add a test in `tests/test_<module>.c` that covers it.
3. Implement it in `src/` with a header in `include/`.
4. Run `make && make test` — both must pass before committing.
5. If the requirement is unclear, add it to SPEC.md §9 (Open Questions) instead of guessing.
