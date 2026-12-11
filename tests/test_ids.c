#define _POSIX_C_SOURCE 200809L

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "ids.h"

static int failures = 0;

#define CHECK(cond) do { \
    if (!(cond)) { \
        fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
        failures++; \
    } \
} while (0)

#define N(a) (sizeof(a) / sizeof((a)[0]))

static bool eq(const uint32_t *a, const uint32_t *b, size_t n)
{
    return n == 0 || memcmp(a, b, n * sizeof(uint32_t)) == 0;
}

// ---- fake getgroups --------------------------------------------------------

typedef struct step {
    int ret;                 // return value; < 0 -> fail with err
    int err;
    const uint32_t *fill;    // copied into list when size > 0 and ret > 0
} step;

static const step *g_steps;
static int g_nsteps;
static int g_calls;
static int g_sizes[64];
static bool g_list_null[64];

static void fake_reset(const step *steps, int n)
{
    g_steps = steps;
    g_nsteps = n;
    g_calls = 0;
}

static int fake_fn(int size, uint32_t list[])
{
    int i = g_calls++;
    if (i < 64) {
        g_sizes[i] = size;
        g_list_null[i] = list == nullptr;
    }
    if (i >= g_nsteps) {
        errno = EIO;
        return -1;
    }
    const step *s = &g_steps[i];
    if (s->ret < 0) {
        errno = s->err;
        return -1;
    }
    if (size > 0 && s->ret > 0) {
        if (s->ret > size) {
            errno = EINVAL;
            return -1;
        }
        memcpy(list, s->fill, (size_t)s->ret * sizeof(uint32_t));
    }
    return s->ret;
}

// returns size + 1 on the first fill call (a misbehaving getgroups), then behaves
static int over_calls;
static int over_sizes[16];
static int over_fn(int size, uint32_t list[])
{
    static const uint32_t data[] = {9, 8, 7};
    int i = over_calls++;
    if (i < 16) {
        over_sizes[i] = size;
    }
    if (size == 0) {
        return i == 0 ? 2 : 3;
    }
    if (i == 1) {
        return size + 1;        // more than requested, nothing written
    }
    if (size < 3) {
        errno = EINVAL;
        return -1;
    }
    memcpy(list, data, sizeof(data));
    return 3;
}

static int always_einval_calls;
static int always_einval_fn(int size, uint32_t list[])
{
    (void)list;
    always_einval_calls++;
    if (size == 0) {
        return 2;
    }
    errno = EINVAL;
    return -1;
}

// ---- tests -----------------------------------------------------------------

static void test_real_process(void)
{
    // F-25, F-28
    CHECK(ch_ids_uid() == (uint32_t)geteuid());
    // F-26, F-28
    CHECK(ch_ids_gid() == (uint32_t)getegid());

    // F-27: same set as direct getgroups(), sorted, unique
    uint32_t *g = nullptr;
    size_t n = 99;
    CHECK(ch_ids_supplementary(&g, &n) == CH_IDS_OK);
    CHECK((g == nullptr) == (n == 0));

    static_assert(_Generic((gid_t)0, uint32_t: true, default: false),
                  "gid_t must be uint32_t");
    int want = getgroups(0, nullptr);
    CHECK(want >= 0);
    if (want >= 0) {
        uint32_t *raw = malloc(((size_t)want + 1) * sizeof(uint32_t));
        CHECK(raw != nullptr);
        if (raw != nullptr) {
            int got = getgroups(want, raw);
            CHECK(got == want);
            if (got >= 0) {
                size_t m = ch_ids_normalize(raw, (size_t)got);
                CHECK(m == n);
                if (m == n && g != nullptr) {
                    CHECK(eq(g, raw, n));
                }
            }
            free(raw);
        }
    }
    for (size_t i = 1; i < n; i++) {
        CHECK(g[i - 1] < g[i]);
    }
    free(g);
}

static void test_normalize(void)
{
    // F-27: empty
    CHECK(ch_ids_normalize(nullptr, 0) == 0);

    // F-27: one element
    uint32_t one[] = {42};
    CHECK(ch_ids_normalize(one, 1) == 1 && one[0] == 42);

    // F-27: unsorted with duplicates
    uint32_t a[] = {999, 27, 27, 0};
    size_t n = ch_ids_normalize(a, N(a));
    const uint32_t ea[] = {0, 27, 999};
    CHECK(n == 3 && eq(a, ea, 3));

    // F-27: all equal
    uint32_t b[] = {7, 7, 7, 7};
    n = ch_ids_normalize(b, N(b));
    CHECK(n == 1 && b[0] == 7);

    // F-27: already sorted
    uint32_t c[] = {1, 2, 3};
    n = ch_ids_normalize(c, N(c));
    const uint32_t ec[] = {1, 2, 3};
    CHECK(n == 3 && eq(c, ec, 3));

    // F-27: reverse sorted
    uint32_t r[] = {5, 4, 3, 2, 1};
    n = ch_ids_normalize(r, N(r));
    const uint32_t er[] = {1, 2, 3, 4, 5};
    CHECK(n == 5 && eq(r, er, 5));

    // F-27, §8: largest IDs, no comparator overflow
    uint32_t d[] = {4294967295u, 0, 4294967294u, 0, 4294967295u};
    n = ch_ids_normalize(d, N(d));
    const uint32_t ed[] = {0, 4294967294u, 4294967295u};
    CHECK(n == 3 && eq(d, ed, 3));

    uint32_t e[] = {4294967294u, 0};
    n = ch_ids_normalize(e, N(e));
    const uint32_t ee[] = {0, 4294967294u};
    CHECK(n == 2 && eq(e, ee, 2));
}

static void test_group_ids(void)
{
    uint32_t *l = nullptr;
    size_t c = 0;

    // F-29: no supplementary groups -> only egid
    CHECK(ch_ids_group_ids(0, nullptr, 0, &l, &c) == CH_IDS_OK);
    CHECK(c == 1 && l != nullptr && l[0] == 0);
    free(l);

    // F-29: example from SPEC (2000, then 27 999)
    uint32_t s1[] = {999, 27};
    CHECK(ch_ids_group_ids(2000, s1, N(s1), &l, &c) == CH_IDS_OK);
    const uint32_t e1[] = {2000, 27, 999};
    CHECK(c == 3 && eq(l, e1, 3));
    free(l);
    // F-29: input not modified
    CHECK(s1[0] == 999 && s1[1] == 27);

    // F-29: egid also in list -> once, first
    uint32_t s2[] = {999, 27, 0, 27};
    CHECK(ch_ids_group_ids(27, s2, N(s2), &l, &c) == CH_IDS_OK);
    const uint32_t e2[] = {27, 0, 999};
    CHECK(c == 3 && eq(l, e2, 3));
    free(l);
    const uint32_t s2orig[] = {999, 27, 0, 27};
    CHECK(eq(s2, s2orig, 4));

    // F-29: egid smaller than all groups
    uint32_t s3[] = {50, 10};
    CHECK(ch_ids_group_ids(1, s3, N(s3), &l, &c) == CH_IDS_OK);
    const uint32_t e3[] = {1, 10, 50};
    CHECK(c == 3 && eq(l, e3, 3));
    free(l);

    // F-29: egid larger than all groups (stays first)
    CHECK(ch_ids_group_ids(100, s3, N(s3), &l, &c) == CH_IDS_OK);
    const uint32_t e4[] = {100, 10, 50};
    CHECK(c == 3 && eq(l, e4, 3));
    free(l);

    // F-29: only supplementary entry equals egid
    uint32_t s5[] = {5, 5};
    CHECK(ch_ids_group_ids(5, s5, N(s5), &l, &c) == CH_IDS_OK);
    CHECK(c == 1 && l[0] == 5);
    free(l);

    // F-29, §8: 4294967294 as egid and as group
    uint32_t s6[] = {4294967294u, 3, 4294967295u, 4294967294u};
    CHECK(ch_ids_group_ids(4294967294u, s6, N(s6), &l, &c) == CH_IDS_OK);
    const uint32_t e6[] = {4294967294u, 3, 4294967295u};
    CHECK(c == 3 && eq(l, e6, 3));
    free(l);

    CHECK(ch_ids_group_ids(0, s6, N(s6), &l, &c) == CH_IDS_OK);
    const uint32_t e7[] = {0, 3, 4294967294u, 4294967295u};
    CHECK(c == 4 && eq(l, e7, 4));
    free(l);

    // §7: invalid arguments, outputs reset
    c = 77;
    l = (uint32_t *)&c;
    CHECK(ch_ids_group_ids(1, s1, N(s1), &l, nullptr) == CH_IDS_ERR_INVALID_ARG);
    CHECK(ch_ids_group_ids(1, s1, N(s1), nullptr, &c) == CH_IDS_ERR_INVALID_ARG);
    CHECK(c == 0);
    c = 77;
    l = (uint32_t *)&c;
    CHECK(ch_ids_group_ids(1, nullptr, 3, &l, &c) == CH_IDS_ERR_INVALID_ARG);
    CHECK(l == nullptr && c == 0);
}

static void test_fetch(void)
{
    uint32_t *g = nullptr;
    size_t n = 0;

    // F-27, §7: size query 0 -> OK, nullptr, 0, one call
    {
        const step st[] = {{0, 0, nullptr}};
        fake_reset(st, 1);
        g = (uint32_t *)&n;
        n = 9;
        CHECK(ch_ids_fetch_groups(fake_fn, &g, &n) == CH_IDS_OK);
        CHECK(g == nullptr && n == 0);
        CHECK(g_calls == 1 && g_sizes[0] == 0);
    }

    // F-27: raw list 5 3 5 -> 3 5; call protocol (size 0, then size 3)
    {
        const uint32_t raw[] = {5, 3, 5};
        const step st[] = {{3, 0, nullptr}, {3, 0, raw}};
        fake_reset(st, 2);
        g = nullptr;
        n = 0;
        CHECK(ch_ids_fetch_groups(fake_fn, &g, &n) == CH_IDS_OK);
        const uint32_t e[] = {3, 5};
        CHECK(n == 2 && g != nullptr && eq(g, e, 2));
        CHECK(g_calls == 2 && g_sizes[0] == 0 && g_list_null[0]);
        CHECK(g_sizes[1] == 3 && !g_list_null[1]);
        free(g);
    }

    // F-27: single group
    {
        const uint32_t raw[] = {4294967294u};
        const step st[] = {{1, 0, nullptr}, {1, 0, raw}};
        fake_reset(st, 2);
        CHECK(ch_ids_fetch_groups(fake_fn, &g, &n) == CH_IDS_OK);
        CHECK(n == 1 && g != nullptr && g[0] == 4294967294u);
        free(g);
    }

    // §7: size query fails with EPERM
    {
        const step st[] = {{-1, EPERM, nullptr}};
        fake_reset(st, 1);
        g = (uint32_t *)&n;
        n = 9;
        errno = 0;
        CHECK(ch_ids_fetch_groups(fake_fn, &g, &n) == CH_IDS_ERR_SYS);
        CHECK(errno == EPERM);
        CHECK(g == nullptr && n == 0);
        CHECK(g_calls == 1);
    }

    // §7: list grows once (EINVAL, then fits)
    {
        const uint32_t raw[] = {9, 8, 7};
        const step st[] = {{2, 0, nullptr}, {-1, EINVAL, nullptr},
                           {3, 0, nullptr}, {3, 0, raw}};
        fake_reset(st, 4);
        CHECK(ch_ids_fetch_groups(fake_fn, &g, &n) == CH_IDS_OK);
        const uint32_t e[] = {7, 8, 9};
        CHECK(n == 3 && g != nullptr && eq(g, e, 3));
        CHECK(g_calls == 4 && g_sizes[2] == 0 && g_sizes[3] == 3);
        free(g);
    }

    // §7: always EINVAL -> ERR_SYS, errno EINVAL, exactly 8 attempts
    {
        always_einval_calls = 0;
        g = (uint32_t *)&n;
        n = 9;
        errno = 0;
        CHECK(ch_ids_fetch_groups(always_einval_fn, &g, &n) == CH_IDS_ERR_SYS);
        CHECK(errno == EINVAL);
        CHECK(g == nullptr && n == 0);
        CHECK(always_einval_calls == 16);
    }

    // §7, DESIGN: fill call returns more than requested -> treated as EINVAL, retried
    {
        over_calls = 0;
        g = nullptr;
        n = 0;
        errno = 0;
        CHECK(ch_ids_fetch_groups(over_fn, &g, &n) == CH_IDS_OK);
        const uint32_t e[] = {7, 8, 9};
        CHECK(n == 3 && g != nullptr && eq(g, e, 3));
        CHECK(over_calls == 4 && over_sizes[0] == 0 && over_sizes[1] == 2
              && over_sizes[2] == 0 && over_sizes[3] == 3);
        free(g);
    }

    // §7: list shrinks between the calls
    {
        const uint32_t raw[] = {2, 1};
        const step st[] = {{4, 0, nullptr}, {2, 0, raw}};
        fake_reset(st, 2);
        CHECK(ch_ids_fetch_groups(fake_fn, &g, &n) == CH_IDS_OK);
        const uint32_t e[] = {1, 2};
        CHECK(n == 2 && g != nullptr && eq(g, e, 2));
        free(g);
    }

    // §7: list shrinks to empty
    {
        const step st[] = {{3, 0, nullptr}, {0, 0, nullptr}};
        fake_reset(st, 2);
        g = (uint32_t *)&n;
        CHECK(ch_ids_fetch_groups(fake_fn, &g, &n) == CH_IDS_OK);
        CHECK(g == nullptr && n == 0);
    }

    // §7: fill fails with EFAULT -> ERR_SYS, no retry
    {
        const step st[] = {{2, 0, nullptr}, {-1, EFAULT, nullptr}};
        fake_reset(st, 2);
        g = (uint32_t *)&n;
        n = 9;
        errno = 0;
        CHECK(ch_ids_fetch_groups(fake_fn, &g, &n) == CH_IDS_ERR_SYS);
        CHECK(errno == EFAULT);
        CHECK(g == nullptr && n == 0);
        CHECK(g_calls == 2);
    }

    // §7: invalid arguments
    {
        const step st[] = {{0, 0, nullptr}};
        fake_reset(st, 1);
        n = 5;
        CHECK(ch_ids_fetch_groups(nullptr, &g, &n) == CH_IDS_ERR_INVALID_ARG);
        CHECK(ch_ids_fetch_groups(fake_fn, nullptr, &n) == CH_IDS_ERR_INVALID_ARG);
        CHECK(ch_ids_fetch_groups(fake_fn, &g, nullptr) == CH_IDS_ERR_INVALID_ARG);
        CHECK(g_calls == 0);
    }
}

static void test_strerror(void)
{
    // §7: messages
    CHECK(strcmp(ch_ids_strerror(CH_IDS_OK), "success") == 0);
    CHECK(strcmp(ch_ids_strerror(CH_IDS_ERR_SYS), "getgroups failed") == 0);
    CHECK(strcmp(ch_ids_strerror(CH_IDS_ERR_NOMEM), "out of memory") == 0);
    CHECK(strcmp(ch_ids_strerror(CH_IDS_ERR_INVALID_ARG), "invalid argument") == 0);
    const char *u = ch_ids_strerror((ch_ids_status)12345);
    CHECK(u != nullptr && strcmp(u, "unknown error") == 0);
}

int main(void)
{
    test_real_process();
    test_normalize();
    test_group_ids();
    test_fetch();
    test_strerror();

    if (failures == 0) {
        printf("OK\n");
    }
    return failures == 0 ? 0 : 1;
}
