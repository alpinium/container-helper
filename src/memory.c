// memory: --memory-limit (SPEC §4.1, F-03 .. F-07).
// Design: docs/DESIGN.md, section "Module memory".

#include "memory.h"

#include "cgroup.h"

#include <stdckdint.h>
#include <stdlib.h>
#include <string.h>

ch_status ch_memory_total(const char *root, uint64_t *bytes)
{
    char *text;
    ch_status st = ch_read_file(root, "/proc/meminfo", &text, nullptr);
    if (st != CH_OK)
        return st;
    size_t len;
    const char *v = ch_status_value(text, "MemTotal", &len);
    st = CH_ERR_FORMAT;
    if (v != nullptr) {
        // "16384 kB"
        size_t digits = 0;
        while (digits < len && v[digits] >= '0' && v[digits] <= '9')
            digits++;
        const char *unit = v + digits;
        size_t ulen = len - digits;
        while (ulen > 0 && (*unit == ' ' || *unit == '\t')) {
            unit++;
            ulen--;
        }
        uint64_t kb;
        if (ulen == 2 && memcmp(unit, "kB", 2) == 0 && ch_parse_u64(v, digits, &kb) == CH_OK
            && kb > 0 && !ckd_mul(bytes, kb, (uint64_t)1024))
            st = CH_OK;
    }
    free(text);
    return st;
}

typedef struct v2_ctx {
    bool has_limit;
    bool bad;
    uint64_t limit;
} v2_ctx;

static void visit_memory_max(const char *content, void *p)
{
    v2_ctx *ctx = p;
    if (content == nullptr) {
        ctx->bad = true;
        return;
    }
    if (strcmp(content, "max") == 0)
        return;
    uint64_t v;
    ch_status st = ch_parse_u64(content, strlen(content), &v);
    if (st == CH_ERR_RANGE)
        return; // SPEC §7: does not fit into 64 bits -> no limit
    if (st != CH_OK) {
        ctx->bad = true;
        return;
    }
    if (!ctx->has_limit || v < ctx->limit)
        ctx->limit = v;
    ctx->has_limit = true;
}

// The cgroup limit, if any. Returns false for "no limit" or unusable information.
static bool cgroup_limit(const char *root, uint64_t memtotal, uint64_t *limit)
{
    ch_mountinfo mi;
    if (ch_mountinfo_load(root, &mi) != CH_OK)
        return false;
    ch_cgroup cg;
    bool found = false;
    if (ch_cgroup_find(root, &mi, "memory", &cg) == CH_OK) {
        if (cg.version == 2) {
            v2_ctx ctx = {};
            if (ch_cgroup_walk(root, &cg, "memory.max", visit_memory_max, &ctx) == CH_OK
                && !ctx.bad && ctx.has_limit) {
                *limit = ctx.limit;
                found = true;
            }
        } else if (cg.version == 1) {
            char *content;
            if (ch_cgroup_read(root, &cg, "memory.limit_in_bytes", &content) == CH_OK) {
                uint64_t v;
                if (ch_parse_u64(content, strlen(content), &v) == CH_OK && v <= memtotal) {
                    *limit = v;
                    found = true;
                }
                free(content);
            }
        }
        ch_cgroup_free(&cg);
    }
    ch_mountinfo_free(&mi);
    return found;
}

ch_status ch_memory_limit(const char *root, uint64_t *bytes)
{
    uint64_t total;
    ch_status st = ch_memory_total(root, &total);
    if (st != CH_OK)
        return st;
    uint64_t limit;
    *bytes = cgroup_limit(root, total, &limit) && limit < total ? limit : total;
    return CH_OK;
}
