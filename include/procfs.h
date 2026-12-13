#ifndef CONTAINER_HELPER_PROCFS_H
#define CONTAINER_HELPER_PROCFS_H

/*
 * procfs: shared helpers for reading /proc, /sys and cgroup files, used by the
 * memory, cpu, caps, privileged and rootfs modules. Design: docs/DESIGN.md,
 * section "Module procfs".
 *
 * Every function that touches the file system takes a `root` prefix: nullptr or ""
 * means the real file system; tests pass the path of a fake tree, e.g. "/tmp/x", and
 * "/proc/self/status" is then read from "/tmp/x/proc/self/status" (SPEC §9,
 * testability: internal API parameter, not exposed in the CLI).
 *
 * Library code never prints.
 */

#include <stddef.h>
#include <stdint.h>

typedef enum ch_status {
    CH_OK = 0,
    CH_ERR_NOENT,   /* file does not exist (ENOENT / ENOTDIR) */
    CH_ERR_IO,      /* file exists but cannot be opened or read; errno preserved */
    CH_ERR_FORMAT,  /* content is malformed */
    CH_ERR_RANGE,   /* a number does not fit into 64 bits */
    CH_ERR_NOMEM,   /* allocation failed */
} ch_status;

/* Static, human-readable text for a status, never nullptr. */
[[nodiscard]] const char *ch_strerror(ch_status st);

/*
 * Join two path parts with exactly one '/' between them ("a/" + "/b" -> "a/b").
 * Either part may be nullptr or "". Returns a malloc'ed string or nullptr (ENOMEM).
 */
[[nodiscard]] char *ch_path_join(const char *a, const char *b);

/*
 * Read the whole file `root` + `path` into a malloc'ed, NUL-terminated buffer.
 * Works for /proc files that report size 0. On success *out owns the buffer and
 * *len (if non-null) is its length; on error *out == nullptr.
 */
[[nodiscard]] ch_status ch_read_file(const char *root, const char *path, char **out, size_t *len);

/* true if `root` + `path` exists and is a directory. */
[[nodiscard]] bool ch_is_dir(const char *root, const char *path);

/* Remove trailing whitespace (newline) in place; returns s. */
char *ch_rtrim(char *s);

/*
 * Parse a whole string as a number; leading/trailing whitespace is not allowed.
 * CH_ERR_FORMAT for anything but digits (hex digits for _hex64, an optional '-' for _i64),
 * CH_ERR_RANGE on 64-bit overflow.
 */
[[nodiscard]] ch_status ch_parse_u64(const char *s, size_t len, uint64_t *out);
[[nodiscard]] ch_status ch_parse_i64(const char *s, size_t len, int64_t *out);
[[nodiscard]] ch_status ch_parse_hex64(const char *s, size_t len, uint64_t *out);

/*
 * true if the comma-separated list `opts` contains `item` as a whole element
 * ("rw,errors=remount-ro" contains "rw" but not "ro").
 */
[[nodiscard]] bool ch_opt_has(const char *opts, const char *item);

/*
 * Find the line "<key>:<whitespace><value>" in a /proc/self/status-like text.
 * Returns a pointer to the value (leading spaces/tabs skipped) and stores its length
 * up to the end of the line in *len, or nullptr if there is no such line.
 */
[[nodiscard]] const char *ch_status_value(const char *text, const char *key, size_t *len);

/* ---- /proc/self/mountinfo ----------------------------------------------------- */

typedef struct ch_mount {
    const char *root;        /* field 4: root of the mount within its filesystem */
    const char *mount_point; /* field 5: mount point, octal escapes decoded */
    const char *opts;        /* field 6: per-mount options */
    const char *fstype;      /* first field after " - " */
    const char *super_opts;  /* last field: superblock options */
} ch_mount;

typedef struct ch_mountinfo {
    char *text;              /* owned buffer; the ch_mount strings point into it */
    ch_mount *mounts;        /* owned array, in file order */
    size_t count;
} ch_mountinfo;

/*
 * Parse mountinfo text. Takes ownership of `text` (it is modified and freed by
 * ch_mountinfo_free, also on error). Malformed lines are skipped.
 */
[[nodiscard]] ch_status ch_mountinfo_parse(char *text, ch_mountinfo *mi);

/* Read and parse `root`/proc/self/mountinfo. */
[[nodiscard]] ch_status ch_mountinfo_load(const char *root, ch_mountinfo *mi);

/* Free everything owned by mi and reset it; safe on a zeroed struct. */
void ch_mountinfo_free(ch_mountinfo *mi);

/* The last mount with this mount point (the one the process sees), or nullptr. */
[[nodiscard]] const ch_mount *ch_mountinfo_find(const ch_mountinfo *mi, const char *mount_point);

#endif /* CONTAINER_HELPER_PROCFS_H */
