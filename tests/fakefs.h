// fakefs: build a fake file tree (/proc, /sys/fs/cgroup, ...) in a temporary directory
// for the unit tests. Header-only; every function is static.

#ifndef CONTAINER_HELPER_TESTS_FAKEFS_H
#define CONTAINER_HELPER_TESTS_FAKEFS_H

#define _XOPEN_SOURCE 700

#include <ftw.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int failures = 0;

#define CHECK(cond) do { \
    if (!(cond)) { \
        fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
        failures++; \
    } \
} while (0)

static char fake_root[256];

static int rm_entry(const char *path, const struct stat *st, int flag, struct FTW *ftw)
{
    (void)st; (void)flag; (void)ftw;
    return remove(path);
}

static void fake_cleanup(void)
{
    if (fake_root[0] != '\0')
        nftw(fake_root, rm_entry, 16, FTW_DEPTH | FTW_PHYS);
    fake_root[0] = '\0';
}

// Start a new, empty fake tree; returns its path.
static const char *fake_new(void)
{
    fake_cleanup();
    const char *tmp = getenv("TMPDIR");
    snprintf(fake_root, sizeof fake_root, "%s/ch-test-XXXXXX",
             tmp != nullptr && tmp[0] != '\0' ? tmp : "/tmp");
    if (mkdtemp(fake_root) == nullptr) {
        perror("mkdtemp");
        exit(1);
    }
    return fake_root;
}

static void mkdirs(const char *path)
{
    char buf[1024];
    snprintf(buf, sizeof buf, "%s", path);
    for (char *p = buf + 1; *p != '\0'; p++) {
        if (*p == '/') {
            *p = '\0';
            mkdir(buf, 0755);
            *p = '/';
        }
    }
    mkdir(buf, 0755);
}

// Create directory `path` (absolute, inside the fake tree).
[[maybe_unused]] static void fake_dir(const char *path)
{
    char full[1024];
    snprintf(full, sizeof full, "%s%s", fake_root, path);
    mkdirs(full);
}

// Write `content` to `path` (absolute, inside the fake tree), creating parent directories.
[[maybe_unused]] static void fake_file(const char *path, const char *content)
{
    char full[1024];
    snprintf(full, sizeof full, "%s%s", fake_root, path);
    char *slash = strrchr(full, '/');
    *slash = '\0';
    mkdirs(full);
    *slash = '/';
    FILE *f = fopen(full, "w");
    if (f == nullptr || fputs(content, f) == EOF || fclose(f) != 0) {
        perror(full);
        exit(1);
    }
}

static int fake_finish(const char *name)
{
    fake_cleanup();
    if (failures != 0) {
        fprintf(stderr, "%s: %d check(s) failed\n", name, failures);
        return 1;
    }
    printf("%s: all checks passed\n", name);
    return 0;
}

#endif /* CONTAINER_HELPER_TESTS_FAKEFS_H */
