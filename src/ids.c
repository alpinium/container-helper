// ids: effective UID/GID and supplementary GIDs (SPEC.md §4.6, F-25 .. F-29).
// Design: docs/DESIGN.md, section "Module ids".

#define _POSIX_C_SOURCE 200809L

#include "ids.h"

#include <errno.h>
#include <stdckdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <unistd.h>

static_assert(_Generic((gid_t *)nullptr, uint32_t *: true, default: false),
              "gid_t must be uint32_t");
static_assert(_Generic((uid_t *)nullptr, uint32_t *: true, default: false),
              "uid_t must be uint32_t");

constexpr int FETCH_ATTEMPTS = 8;

uint32_t ch_ids_uid(void)
{
    return (uint32_t)geteuid();
}

uint32_t ch_ids_gid(void)
{
    return (uint32_t)getegid();
}

ch_ids_status ch_ids_supplementary(uint32_t **groups, size_t *count)
{
    return ch_ids_fetch_groups(getgroups, groups, count);
}

static int cmp_u32(const void *a, const void *b)
{
    uint32_t x = *(const uint32_t *)a;
    uint32_t y = *(const uint32_t *)b;
    return (x > y) - (x < y);
}

size_t ch_ids_normalize(uint32_t *groups, size_t count)
{
    if (count == 0)
        return 0;
    if (count == 1)
        return 1;
    qsort(groups, count, sizeof groups[0], cmp_u32);
    size_t out = 1;
    for (size_t i = 1; i < count; i++) {
        if (groups[i] != groups[out - 1])
            groups[out++] = groups[i];
    }
    return out;
}

ch_ids_status ch_ids_fetch_groups(ch_ids_getgroups_fn *fn, uint32_t **groups, size_t *count)
{
    if (groups != nullptr)
        *groups = nullptr;
    if (count != nullptr)
        *count = 0;
    if (fn == nullptr || groups == nullptr || count == nullptr)
        return CH_IDS_ERR_INVALID_ARG;

    for (int attempt = 0; attempt < FETCH_ATTEMPTS; attempt++) {
        int n = fn(0, nullptr);
        if (n < 0)
            return CH_IDS_ERR_SYS;
        if (n == 0)
            return CH_IDS_OK;

        size_t bytes;
        if (ckd_mul(&bytes, (size_t)n, sizeof(uint32_t))) {
            errno = ENOMEM;
            return CH_IDS_ERR_NOMEM;
        }
        uint32_t *buf = malloc(bytes);
        if (buf == nullptr) {
            errno = ENOMEM;
            return CH_IDS_ERR_NOMEM;
        }

        int m = fn(n, buf);
        if (m > n) {
            m = -1;
            errno = EINVAL;
        }
        if (m >= 0) {
            if (m == 0) {
                free(buf);
                return CH_IDS_OK;
            }
            *count = ch_ids_normalize(buf, (size_t)m);
            *groups = buf;
            return CH_IDS_OK;
        }
        int saved = errno;
        free(buf);
        errno = saved;
        if (saved != EINVAL)
            return CH_IDS_ERR_SYS;
    }
    errno = EINVAL;
    return CH_IDS_ERR_SYS;
}

ch_ids_status ch_ids_group_ids(uint32_t egid, const uint32_t *suppl, size_t nsuppl,
                               uint32_t **list, size_t *count)
{
    if (list != nullptr)
        *list = nullptr;
    if (count != nullptr)
        *count = 0;
    if (list == nullptr || count == nullptr || (suppl == nullptr && nsuppl > 0))
        return CH_IDS_ERR_INVALID_ARG;

    size_t total, bytes;
    if (ckd_add(&total, nsuppl, (size_t)1) || ckd_mul(&bytes, total, sizeof(uint32_t))) {
        errno = ENOMEM;
        return CH_IDS_ERR_NOMEM;
    }
    uint32_t *buf = malloc(bytes);
    if (buf == nullptr) {
        errno = ENOMEM;
        return CH_IDS_ERR_NOMEM;
    }
    buf[0] = egid;
    if (nsuppl > 0)
        memcpy(buf + 1, suppl, nsuppl * sizeof(uint32_t));
    size_t k = ch_ids_normalize(buf + 1, nsuppl);

    size_t remaining = k;
    for (size_t i = 0; i < k; i++) {
        if (buf[1 + i] == egid) {
            memmove(buf + 1 + i, buf + 2 + i, (k - i - 1) * sizeof(uint32_t));
            remaining--;
            break;
        }
    }
    *list = buf;
    *count = 1 + remaining;
    return CH_IDS_OK;
}

const char *ch_ids_strerror(ch_ids_status status)
{
    switch (status) {
    case CH_IDS_OK:              return "success";
    case CH_IDS_ERR_SYS:         return "getgroups failed";
    case CH_IDS_ERR_NOMEM:       return "out of memory";
    case CH_IDS_ERR_INVALID_ARG: return "invalid argument";
    }
    return "unknown error";
}
