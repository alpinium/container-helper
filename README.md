# container-helper

A command-line tool written in C23. Specification: [docs/SPEC.md](docs/SPEC.md).

## Layout

```
docs/SPEC.md   specification (what the program must do)
include/       public headers (.h)
src/           sources (.c), main.c = entry point
tests/         tests, every test_*.c file is a standalone program
Makefile       build
bin/           build output (in .gitignore): container-helper, obj/*.o, test/test_*
```

## Build and Test

```sh
make          # build ./bin/container-helper
make test     # build and run the tests
make smoke    # run smoke tests against the built binary (tests/smoke.sh)
make clean
```

Compiled with `-std=c23 -pedantic -Wall -Wextra -Werror`.
