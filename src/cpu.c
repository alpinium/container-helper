// cpu: --cpu-limit (SPEC §4.2, F-08 .. F-12).
// Design: docs/DESIGN.md, section "Module cpu".

#define _DEFAULT_SOURCE // _SC_NPROCESSORS_ONLN

#include "cpu.h"

#include "cgroup.h"

#include <stdckdint.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

long ch_cpu_os_count(void)
{
    return sysconf(_SC_NPROCESSORS_ONLN);
}

static size_t span_digits(const char *s)
{
    size_t n = 0;
    while (s[n] >= '0' && s[n] <= '9')
        n++;
    return n;
}

ch_status ch_cpu_list_count(const char *list, uint64_t *count)
{
    size_t len = strlen(list);
    while (len > 0 && (list[len - 1] == '\n' || list[len - 1] == ' ' || list[len - 1] == '\t'))
        len--;
    if (len == 0)
        return CH_ERR_FORMAT;
    uint64_t total = 0;
    size_t i = 0;
    for (;;) {
        size_t d = span_digits(list + i);
        uint64_t a, b;
        if (d == 0 || i + d > len || ch_parse_u64(list + i, d, &a) != CH_OK)
            return CH_ERR_FORMAT;
        i += d;
        b = a;
        if (i < len && list[i] == '-') {
            i++;
            d = span_digits(list + i);
            if (d == 0 || i + d > len || ch_parse_u64(list + i, d, &b) != CH_OK)
                return CH_ERR_FORMAT;
            i += d;
            if (b < a)
                return CH_ERR_FORMAT;
        }
        if (ckd_add(&total, total, b - a) || ckd_add(&total, total, (uint64_t)1))
            return CH_ERR_RANGE;
        if (i == len)
            break;
        if (list[i] != ',')
            return CH_ERR_FORMAT;
        i++;
    }
    *count = total;
    return CH_OK;
}

// ceil(quota / period) for quota > 0, period > 0
static uint64_t ceil_div(uint64_t q, uint64_t p)
{
    return q / p + (q % p != 0);
}

ch_status ch_cpu_parse_max(const char *line, bool *limited, uint64_t *cpus)
{
    const char *sp = strchr(line, ' ');
    if (sp == nullptr)
        return CH_ERR_FORMAT;
    size_t qlen = (size_t)(sp - line);
    const char *per = sp + 1;
    size_t plen = strlen(per);
    while (plen > 0 && (per[plen - 1] == '\n' || per[plen - 1] == ' '))
        plen--;
    uint64_t period;
    if (ch_parse_u64(per, plen, &period) != CH_OK || period == 0)
        return CH_ERR_FORMAT;
    if (qlen == 3 && memcmp(line, "max", 3) == 0) {
        *limited = false;
        return CH_OK;
    }
    int64_t quota;
    if (ch_parse_i64(line, qlen, &quota) != CH_OK || quota <= 0)
        return CH_ERR_FORMAT;
    *limited = true;
    *cpus = ceil_div((uint64_t)quota, period);
    return CH_OK;
}

typedef struct quota_ctx {
    bool limited;
    uint64_t cpus;
} quota_ctx;

static void take(quota_ctx *ctx, uint64_t cpus)
{
    if (!ctx->limited || cpus < ctx->cpus)
        ctx->cpus = cpus;
    ctx->limited = true;
}

// v2: a malformed or unreadable cpu.max at one level is ignored; the others still count.
// The lowest quota/period wins; ceil is monotonic, so min(ceil(x)) == ceil(min(x)).
static void visit_cpu_max(const char *content, void *p)
{
    bool limited;
    uint64_t cpus;
    if (content != nullptr && ch_cpu_parse_max(content, &limited, &cpus) == CH_OK && limited)
        take(p, cpus);
}

static bool read_i64(const char *root, const ch_cgroup *cg, const char *file,
                            int64_t *out)
{
    char *s;
    if (ch_cgroup_read(root, cg, file, &s) != CH_OK)
        return false;
    bool ok = ch_parse_i64(s, strlen(s), out) == CH_OK;
    free(s);
    return ok;
}

static void quota_limit(const char *root, const ch_mountinfo *mi, quota_ctx *ctx)
{
    ch_cgroup cg;
    if (ch_cgroup_find(root, mi, "cpu", &cg) != CH_OK)
        return;
    if (cg.version == 2) {
        (void)ch_cgroup_walk(root, &cg, "cpu.max", visit_cpu_max, ctx);
    } else if (cg.version == 1) {
        int64_t quota, period;
        if (read_i64(root, &cg, "cpu.cfs_quota_us", &quota)
            && read_i64(root, &cg, "cpu.cfs_period_us", &period)
            && quota != -1 && quota > 0 && period > 0)
            take(ctx, ceil_div((uint64_t)quota, (uint64_t)period));
    }
    ch_cgroup_free(&cg);
}

static void cpuset_limit(const char *root, const ch_mountinfo *mi, quota_ctx *ctx)
{
    ch_cgroup cg;
    if (ch_cgroup_find(root, mi, "cpuset", &cg) != CH_OK)
        return;
    char *s = nullptr;
    ch_status st = CH_ERR_NOENT;
    if (cg.version == 2) {
        st = ch_cgroup_read(root, &cg, "cpuset.cpus.effective", &s);
    } else if (cg.version == 1) {
        st = ch_cgroup_read(root, &cg, "cpuset.effective_cpus", &s);
        if (st == CH_ERR_NOENT)
            st = ch_cgroup_read(root, &cg, "cpuset.cpus", &s);
    }
    uint64_t n;
    if (st == CH_OK && ch_cpu_list_count(s, &n) == CH_OK)
        take(ctx, n);
    free(s);
    ch_cgroup_free(&cg);
}

ch_status ch_cpu_limit(const char *root, long os_cpus, uint64_t *cpus)
{
    if (os_cpus <= 0)
        return CH_ERR_IO;
    quota_ctx ctx = { .limited = true, .cpus = (uint64_t)os_cpus };
    ch_mountinfo mi;
    if (ch_mountinfo_load(root, &mi) == CH_OK) {
        quota_limit(root, &mi, &ctx);
        cpuset_limit(root, &mi, &ctx);
        ch_mountinfo_free(&mi);
    }
    *cpus = ctx.cpus < 1 ? 1 : ctx.cpus;
    return CH_OK;
}
