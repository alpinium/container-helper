// Tests for the shared helpers in include/procfs.h (mountinfo, numbers, options).

#include "fakefs.h"

#include "procfs.h"

static void test_numbers(void)
{
    uint64_t u;
    int64_t i;
    CHECK(ch_parse_u64("0", 1, &u) == CH_OK && u == 0);
    CHECK(ch_parse_u64("18446744073709551615", 20, &u) == CH_OK && u == UINT64_MAX);
    CHECK(ch_parse_u64("18446744073709551616", 20, &u) == CH_ERR_RANGE);
    CHECK(ch_parse_u64("12a", 3, &u) == CH_ERR_FORMAT);
    CHECK(ch_parse_u64("", 0, &u) == CH_ERR_FORMAT);
    CHECK(ch_parse_u64(" 1", 2, &u) == CH_ERR_FORMAT);
    CHECK(ch_parse_i64("-1", 2, &i) == CH_OK && i == -1);
    CHECK(ch_parse_i64("-", 1, &i) == CH_ERR_FORMAT);
    CHECK(ch_parse_i64("150000", 6, &i) == CH_OK && i == 150000);
    CHECK(ch_parse_i64("9223372036854775808", 19, &i) == CH_ERR_RANGE);
    CHECK(ch_parse_hex64("000001ffffffffff", 16, &u) == CH_OK && u == 0x1ffffffffffu);
    CHECK(ch_parse_hex64("00000000a80425fb", 16, &u) == CH_OK && u == 0xa80425fbu);
    CHECK(ch_parse_hex64("ffffffffffffffff", 16, &u) == CH_OK && u == UINT64_MAX);
    CHECK(ch_parse_hex64("1ffffffffffffffff", 17, &u) == CH_ERR_RANGE);
    CHECK(ch_parse_hex64("00000000000000000001", 20, &u) == CH_OK && u == 1);
    CHECK(ch_parse_hex64("xyz", 3, &u) == CH_ERR_FORMAT);
}

static void test_opts_and_status(void)
{
    CHECK(ch_opt_has("rw,relatime", "rw"));
    CHECK(ch_opt_has("rw,ro", "ro"));
    CHECK(!ch_opt_has("rw,errors=remount-ro", "ro"));
    CHECK(!ch_opt_has("rwx", "rw"));
    CHECK(ch_opt_has("ro", "ro"));

    const char *st = "Name:\tx\nCapEff:\t0000000000000001\nSeccomp:\t2\n";
    size_t len;
    const char *v = ch_status_value(st, "CapEff", &len);
    CHECK(v != nullptr && len == 16 && strncmp(v, "0000000000000001", 16) == 0);
    v = ch_status_value(st, "Seccomp", &len);
    CHECK(v != nullptr && len == 1 && v[0] == '2');
    CHECK(ch_status_value(st, "CapBnd", &len) == nullptr);
    CHECK(ch_status_value(st, "Cap", &len) == nullptr);
}

static void test_path_join(void)
{
    char *p = ch_path_join("/sys/fs/cgroup", "/");
    CHECK(strcmp(p, "/sys/fs/cgroup") == 0);
    free(p);
    p = ch_path_join("/sys/fs/cgroup/", "/a/b");
    CHECK(strcmp(p, "/sys/fs/cgroup/a/b") == 0);
    free(p);
    p = ch_path_join("/", "/");
    CHECK(strcmp(p, "/") == 0);
    free(p);
}

static void test_mountinfo(void)
{
    const char *text =
        "29 1 254:0 / / rw,relatime shared:1 - ext4 /dev/sda1 rw,errors=remount-ro\n"
        "garbage line\n"
        "33 23 0:28 / /sys/fs/cgroup rw,nosuid shared:9 master:1 - cgroup2 cgroup2 rw\n"
        "40 29 0:30 /x /mnt/with\\040space ro - tmpfs tmpfs ro\n";
    char *buf = malloc(strlen(text) + 1);
    strcpy(buf, text);
    ch_mountinfo mi;
    CHECK(ch_mountinfo_parse(buf, &mi) == CH_OK);
    CHECK(mi.count == 3);
    const ch_mount *m = ch_mountinfo_find(&mi, "/sys/fs/cgroup");
    CHECK(m != nullptr && strcmp(m->fstype, "cgroup2") == 0 && strcmp(m->root, "/") == 0);
    m = ch_mountinfo_find(&mi, "/mnt/with space");
    CHECK(m != nullptr && strcmp(m->root, "/x") == 0 && strcmp(m->opts, "ro") == 0);
    m = ch_mountinfo_find(&mi, "/");
    CHECK(m != nullptr && strcmp(m->super_opts, "rw,errors=remount-ro") == 0);
    CHECK(ch_mountinfo_find(&mi, "/nope") == nullptr);
    ch_mountinfo_free(&mi);

    fake_new();
    CHECK(ch_mountinfo_load(fake_root, &mi) == CH_ERR_NOENT);
    fake_file("/proc/self/mountinfo", text);
    CHECK(ch_mountinfo_load(fake_root, &mi) == CH_OK && mi.count == 3);
    ch_mountinfo_free(&mi);
}

static void test_read_file(void)
{
    fake_new();
    char *s;
    size_t len;
    CHECK(ch_read_file(fake_root, "/missing", &s, &len) == CH_ERR_NOENT && s == nullptr);
    CHECK(ch_read_file(fake_root, "/missing/dir/file", &s, &len) == CH_ERR_NOENT);
    // larger than the initial buffer
    char big[10000];
    memset(big, 'a', sizeof big - 1);
    big[sizeof big - 1] = '\0';
    fake_file("/big", big);
    CHECK(ch_read_file(fake_root, "/big", &s, &len) == CH_OK && len == sizeof big - 1);
    free(s);
    fake_dir("/d");
    CHECK(ch_is_dir(fake_root, "/d"));
    CHECK(!ch_is_dir(fake_root, "/big"));
    CHECK(ch_read_file(fake_root, "/d", &s, &len) == CH_ERR_IO && s == nullptr);
}

int main(void)
{
    test_numbers();
    test_opts_and_status();
    test_path_join();
    test_mountinfo();
    test_read_file();
    return fake_finish("test_procfs");
}
