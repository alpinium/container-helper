// procfs: shared file and parsing helpers (see include/procfs.h).

#define _POSIX_C_SOURCE 200809L

#include "procfs.h"

#include <errno.h>
#include <stdckdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

constexpr size_t READ_LIMIT = 16u * 1024u * 1024u; // larger files are treated as I/O errors

const char *ch_strerror(ch_status st)
{
    switch (st) {
    case CH_OK:         return "success";
    case CH_ERR_NOENT:  return "file not found";
    case CH_ERR_IO:     return "read error";
    case CH_ERR_FORMAT: return "malformed content";
    case CH_ERR_RANGE:  return "number out of range";
    case CH_ERR_NOMEM:  return "out of memory";
    }
    return "unknown error";
}

char *ch_path_join(const char *a, const char *b)
{
    if (a == nullptr)
        a = "";
    if (b == nullptr)
        b = "";
    size_t la = strlen(a);
    while (la > 0 && a[la - 1] == '/')
        la--;
    while (*b == '/')
        b++;
    size_t lb = strlen(b);
    // a + '/' + b + NUL
    char *p = malloc(la + lb + 2);
    if (p == nullptr)
        return nullptr;
    memcpy(p, a, la);
    p[la] = '/';
    memcpy(p + la + 1, b, lb);
    p[la + 1 + lb] = '\0';
    // "" + "" -> "/" is fine; "x" + "" -> "x/": drop a trailing slash unless the path is "/".
    size_t n = la + 1 + lb;
    if (n > 1 && p[n - 1] == '/')
        p[n - 1] = '\0';
    return p;
}

static char *full_path(const char *root, const char *path)
{
    if (root == nullptr || root[0] == '\0') {
        char *p = malloc(strlen(path) + 1);
        if (p != nullptr)
            strcpy(p, path);
        return p;
    }
    return ch_path_join(root, path);
}

static ch_status status_from_errno(int err)
{
    if (err == ENOENT || err == ENOTDIR)
        return CH_ERR_NOENT;
    if (err == ENOMEM)
        return CH_ERR_NOMEM;
    return CH_ERR_IO;
}

ch_status ch_read_file(const char *root, const char *path, char **out, size_t *len)
{
    *out = nullptr;
    if (len != nullptr)
        *len = 0;
    char *fp = full_path(root, path);
    if (fp == nullptr)
        return CH_ERR_NOMEM;
    FILE *f = fopen(fp, "r");
    int err = errno;
    free(fp);
    if (f == nullptr)
        return status_from_errno(err);

    size_t cap = 4096, n = 0;
    char *buf = malloc(cap);
    if (buf == nullptr) {
        fclose(f);
        return CH_ERR_NOMEM;
    }
    for (;;) {
        if (cap - n < 2) {
            size_t ncap;
            if (ckd_mul(&ncap, cap, (size_t)2) || ncap > READ_LIMIT) {
                free(buf);
                fclose(f);
                return CH_ERR_IO;
            }
            char *nb = realloc(buf, ncap);
            if (nb == nullptr) {
                free(buf);
                fclose(f);
                return CH_ERR_NOMEM;
            }
            buf = nb;
            cap = ncap;
        }
        size_t r = fread(buf + n, 1, cap - n - 1, f);
        n += r;
        if (r == 0) {
            if (ferror(f)) {
                err = errno;
                free(buf);
                fclose(f);
                errno = err;
                return err == ENOMEM ? CH_ERR_NOMEM : CH_ERR_IO;
            }
            break;
        }
    }
    fclose(f);
    buf[n] = '\0';
    *out = buf;
    if (len != nullptr)
        *len = n;
    return CH_OK;
}

bool ch_is_dir(const char *root, const char *path)
{
    char *fp = full_path(root, path);
    if (fp == nullptr)
        return false;
    struct stat st;
    bool ok = stat(fp, &st) == 0 && S_ISDIR(st.st_mode);
    free(fp);
    return ok;
}

char *ch_rtrim(char *s)
{
    size_t n = strlen(s);
    while (n > 0 && (s[n - 1] == '\n' || s[n - 1] == ' ' || s[n - 1] == '\t' || s[n - 1] == '\r'))
        s[--n] = '\0';
    return s;
}

ch_status ch_parse_u64(const char *s, size_t len, uint64_t *out)
{
    if (len == 0)
        return CH_ERR_FORMAT;
    uint64_t v = 0;
    bool overflow = false;
    for (size_t i = 0; i < len; i++) {
        if (s[i] < '0' || s[i] > '9')
            return CH_ERR_FORMAT;
        if (ckd_mul(&v, v, (uint64_t)10) || ckd_add(&v, v, (uint64_t)(s[i] - '0')))
            overflow = true; // keep scanning: a later non-digit is still a format error
    }
    if (overflow)
        return CH_ERR_RANGE;
    *out = v;
    return CH_OK;
}

ch_status ch_parse_i64(const char *s, size_t len, int64_t *out)
{
    bool neg = len > 0 && s[0] == '-';
    uint64_t u;
    ch_status st = ch_parse_u64(s + neg, len - neg, &u);
    if (st != CH_OK)
        return st;
    if (neg) {
        if (u > (uint64_t)INT64_MAX + 1u)
            return CH_ERR_RANGE;
        *out = u == (uint64_t)INT64_MAX + 1u ? INT64_MIN : -(int64_t)u;
    } else {
        if (u > (uint64_t)INT64_MAX)
            return CH_ERR_RANGE;
        *out = (int64_t)u;
    }
    return CH_OK;
}

ch_status ch_parse_hex64(const char *s, size_t len, uint64_t *out)
{
    if (len == 0)
        return CH_ERR_FORMAT;
    uint64_t v = 0;
    size_t digits = 0;
    for (size_t i = 0; i < len; i++) {
        char c = s[i];
        unsigned d;
        if (c >= '0' && c <= '9')
            d = (unsigned)(c - '0');
        else if (c >= 'a' && c <= 'f')
            d = (unsigned)(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F')
            d = (unsigned)(c - 'A' + 10);
        else
            return CH_ERR_FORMAT;
        if (digits > 0 || d != 0)
            digits++; // significant digits only, leading zeros are fine
        v = (v << 4) | d;
    }
    if (digits > 16)
        return CH_ERR_RANGE;
    *out = v;
    return CH_OK;
}

bool ch_opt_has(const char *opts, const char *item)
{
    if (opts == nullptr || item == nullptr)
        return false;
    size_t n = strlen(item);
    const char *p = opts;
    for (;;) {
        const char *comma = strchr(p, ',');
        size_t len = comma != nullptr ? (size_t)(comma - p) : strlen(p);
        if (len == n && memcmp(p, item, n) == 0)
            return true;
        if (comma == nullptr)
            return false;
        p = comma + 1;
    }
}

const char *ch_status_value(const char *text, const char *key, size_t *len)
{
    size_t kn = strlen(key);
    for (const char *line = text; line != nullptr && *line != '\0';) {
        const char *nl = strchr(line, '\n');
        if (strncmp(line, key, kn) == 0 && line[kn] == ':') {
            const char *v = line + kn + 1;
            const char *end = nl != nullptr ? nl : v + strlen(v);
            while (v < end && (*v == ' ' || *v == '\t'))
                v++;
            while (end > v && (end[-1] == ' ' || end[-1] == '\t' || end[-1] == '\r'))
                end--;
            *len = (size_t)(end - v);
            return v;
        }
        line = nl != nullptr ? nl + 1 : nullptr;
    }
    *len = 0;
    return nullptr;
}

// ---- mountinfo -----------------------------------------------------------------

// Decode \ooo octal escapes (the kernel escapes space, tab, newline and backslash) in place.
static void unescape(char *s)
{
    char *w = s;
    for (char *r = s; *r != '\0';) {
        if (r[0] == '\\' && r[1] >= '0' && r[1] <= '3' && r[2] >= '0' && r[2] <= '7'
            && r[3] >= '0' && r[3] <= '7') {
            *w++ = (char)(((r[1] - '0') << 6) | ((r[2] - '0') << 3) | (r[3] - '0'));
            r += 4;
        } else {
            *w++ = *r++;
        }
    }
    *w = '\0';
}

// Split the next space-separated field of a NUL-terminated line, in place.
static char *next_field(char **p)
{
    char *s = *p;
    while (*s == ' ')
        s++;
    if (*s == '\0')
        return nullptr;
    char *e = s;
    while (*e != '\0' && *e != ' ')
        e++;
    if (*e == ' ')
        *e++ = '\0';
    *p = e;
    return s;
}

static bool parse_line(char *line, ch_mount *m)
{
    char *p = line;
    char *f[6];
    for (int i = 0; i < 6; i++) {
        f[i] = next_field(&p);
        if (f[i] == nullptr)
            return false;
    }
    // optional fields until the "-" separator
    char *t;
    while ((t = next_field(&p)) != nullptr && strcmp(t, "-") != 0)
        ;
    if (t == nullptr)
        return false;
    char *fstype = next_field(&p);
    char *source = next_field(&p);
    char *super = next_field(&p);
    if (fstype == nullptr || source == nullptr || super == nullptr)
        return false;
    unescape(f[3]);
    unescape(f[4]);
    *m = (ch_mount){
        .root = f[3],
        .mount_point = f[4],
        .opts = f[5],
        .fstype = fstype,
        .super_opts = super,
    };
    return true;
}

ch_status ch_mountinfo_parse(char *text, ch_mountinfo *mi)
{
    *mi = (ch_mountinfo){ .text = text };
    size_t lines = 1;
    for (const char *c = text; *c != '\0'; c++)
        lines += *c == '\n';
    size_t bytes;
    if (ckd_mul(&bytes, lines, sizeof(ch_mount))) {
        ch_mountinfo_free(mi);
        return CH_ERR_NOMEM;
    }
    mi->mounts = malloc(bytes);
    if (mi->mounts == nullptr) {
        ch_mountinfo_free(mi);
        return CH_ERR_NOMEM;
    }
    for (char *line = text; line != nullptr && *line != '\0';) {
        char *nl = strchr(line, '\n');
        if (nl != nullptr)
            *nl = '\0';
        ch_mount m;
        if (parse_line(line, &m))
            mi->mounts[mi->count++] = m;
        line = nl != nullptr ? nl + 1 : nullptr;
    }
    return CH_OK;
}

ch_status ch_mountinfo_load(const char *root, ch_mountinfo *mi)
{
    *mi = (ch_mountinfo){};
    char *text;
    ch_status st = ch_read_file(root, "/proc/self/mountinfo", &text, nullptr);
    if (st != CH_OK)
        return st;
    return ch_mountinfo_parse(text, mi);
}

void ch_mountinfo_free(ch_mountinfo *mi)
{
    free(mi->mounts);
    free(mi->text);
    *mi = (ch_mountinfo){};
}

const ch_mount *ch_mountinfo_find(const ch_mountinfo *mi, const char *mount_point)
{
    const ch_mount *found = nullptr;
    for (size_t i = 0; i < mi->count; i++) {
        if (strcmp(mi->mounts[i].mount_point, mount_point) == 0)
            found = &mi->mounts[i];
    }
    return found;
}
