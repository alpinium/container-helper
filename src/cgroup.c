// cgroup: locate the own process's cgroup per controller (SPEC §4.1, §4.2).
// Design: docs/DESIGN.md, section "Module cgroup".

#include "cgroup.h"

#include <stdlib.h>
#include <string.h>

static char *dup_str(const char *s)
{
    char *p = malloc(strlen(s) + 1);
    if (p != nullptr)
        strcpy(p, s);
    return p;
}

// Controller list "cpu,cpuacct" contains `controller` as a whole item.
static bool has_controller(const char *list, size_t len, const char *controller)
{
    size_t n = strlen(controller);
    const char *p = list, *end = list + len;
    while (p <= end) {
        const char *c = memchr(p, ',', (size_t)(end - p));
        const char *e = c != nullptr ? c : end;
        if ((size_t)(e - p) == n && memcmp(p, controller, n) == 0)
            return true;
        if (c == nullptr)
            break;
        p = c + 1;
    }
    return false;
}

// Path of the cgroup relative to the mount root, or the whole path if it is not below it.
static const char *relative(const char *path, const char *mount_root)
{
    size_t n = strlen(mount_root);
    while (n > 0 && mount_root[n - 1] == '/')
        n--;
    if (n == 0)
        return path;
    if (strncmp(path, mount_root, n) == 0 && (path[n] == '\0' || path[n] == '/'))
        return path + n;
    return path;
}

ch_status ch_cgroup_find(const char *root, const ch_mountinfo *mi, const char *controller,
                         ch_cgroup *out)
{
    *out = (ch_cgroup){};
    char *text;
    ch_status st = ch_read_file(root, "/proc/self/cgroup", &text, nullptr);
    if (st != CH_OK)
        return st;

    char *v1_path = nullptr, *v2_path = nullptr;
    for (char *line = text; line != nullptr && *line != '\0';) {
        char *nl = strchr(line, '\n');
        if (nl != nullptr)
            *nl = '\0';
        char *c1 = strchr(line, ':');
        char *c2 = c1 != nullptr ? strchr(c1 + 1, ':') : nullptr;
        if (c2 != nullptr) {
            const char *ctrls = c1 + 1;
            size_t clen = (size_t)(c2 - ctrls);
            bool zero = c1 - line == 1 && line[0] == '0';
            if (zero && clen == 0) {
                if (v2_path == nullptr)
                    v2_path = c2 + 1;
            } else if (v1_path == nullptr && has_controller(ctrls, clen, controller)) {
                v1_path = c2 + 1;
            }
        }
        line = nl != nullptr ? nl + 1 : nullptr;
    }

    const ch_mount *m = nullptr;
    const char *path = nullptr;
    int version = 0;
    if (v1_path != nullptr) {
        for (size_t i = 0; i < mi->count; i++) {
            if (strcmp(mi->mounts[i].fstype, "cgroup") == 0
                && ch_opt_has(mi->mounts[i].super_opts, controller)) {
                m = &mi->mounts[i];
                break;
            }
        }
        path = v1_path;
        version = 1;
    } else if (v2_path != nullptr) {
        for (size_t i = 0; i < mi->count; i++) {
            if (strcmp(mi->mounts[i].fstype, "cgroup2") == 0)
                m = &mi->mounts[i];
        }
        path = v2_path;
        version = 2;
    }
    if (m == nullptr) {
        free(text);
        return CH_OK;
    }

    out->mount = dup_str(m->mount_point);
    out->dir = ch_path_join(m->mount_point, relative(path, m->root));
    free(text);
    if (out->mount == nullptr || out->dir == nullptr) {
        ch_cgroup_free(out);
        return CH_ERR_NOMEM;
    }
    if (version == 2 && strcmp(out->dir, out->mount) != 0 && !ch_is_dir(root, out->dir)) {
        char *d = dup_str(out->mount);
        if (d == nullptr) {
            ch_cgroup_free(out);
            return CH_ERR_NOMEM;
        }
        free(out->dir);
        out->dir = d;
    }
    out->version = version;
    return CH_OK;
}

void ch_cgroup_free(ch_cgroup *cg)
{
    free(cg->mount);
    free(cg->dir);
    *cg = (ch_cgroup){};
}

static ch_status read_in(const char *root, const char *dir, const char *file, char **out)
{
    char *p = ch_path_join(dir, file);
    if (p == nullptr)
        return CH_ERR_NOMEM;
    ch_status st = ch_read_file(root, p, out, nullptr);
    free(p);
    if (st == CH_OK)
        ch_rtrim(*out);
    return st;
}

ch_status ch_cgroup_read(const char *root, const ch_cgroup *cg, const char *file, char **out)
{
    ch_status st = read_in(root, cg->dir, file, out);
    if (st == CH_ERR_NOENT && strcmp(cg->dir, cg->mount) != 0)
        st = read_in(root, cg->mount, file, out);
    return st;
}

ch_status ch_cgroup_walk(const char *root, const ch_cgroup *cg, const char *file,
                         ch_cgroup_visit_fn *fn, void *ctx)
{
    size_t mlen = strlen(cg->mount);
    bool below = strncmp(cg->dir, cg->mount, mlen) == 0;
    char *dir = dup_str(below ? cg->dir : cg->mount);
    if (dir == nullptr)
        return CH_ERR_NOMEM;
    for (;;) {
        char *content;
        ch_status st = read_in(root, dir, file, &content);
        if (st == CH_ERR_NOMEM) {
            free(dir);
            return st;
        }
        if (st == CH_OK) {
            fn(content, ctx);
            free(content);
        } else if (st != CH_ERR_NOENT) {
            fn(nullptr, ctx);
        }
        size_t n = strlen(dir);
        if (n <= mlen)
            break;
        char *slash = strrchr(dir + mlen, '/');
        if (slash == nullptr || slash <= dir + mlen)
            dir[mlen] = '\0';  // next level is the mount root itself
        else
            *slash = '\0';
    }
    free(dir);
    return CH_OK;
}
