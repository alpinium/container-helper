// Tests for --cpu-limit (SPEC §4.2, F-08 .. F-12, §8) against fake file trees.

#include "fakefs.h"

#include "cpu.h"

constexpr long OS = 16;

static const char MI_V2[] =
    "1 0 8:1 / / rw - ext4 /dev/sda1 rw\n"
    "2 1 0:28 / /sys/fs/cgroup ro,nosuid - cgroup2 cgroup rw,nsdelegate\n";

static const char MI_V1[] =
    "1 0 8:1 / / rw - ext4 /dev/sda1 rw\n"
    "4 1 0:31 /docker/abc /sys/fs/cgroup/cpu,cpuacct ro - cgroup cgroup rw,cpu,cpuacct\n"
    "5 1 0:32 /docker/abc /sys/fs/cgroup/cpuset ro - cgroup cgroup rw,cpuset\n";

static const char CG_V1[] = "12:cpuset:/docker/abc\n4:cpu,cpuacct:/docker/abc\n0::/\n";

static uint64_t limit(void)
{
    uint64_t v = 0;
    CHECK(ch_cpu_limit(fake_root, OS, &v) == CH_OK);
    return v;
}

static void v2(const char *cgroup_line)
{
    fake_new();
    fake_file("/proc/self/mountinfo", MI_V2);
    fake_file("/proc/self/cgroup", cgroup_line);
}

static void v1(void)
{
    fake_new();
    fake_file("/proc/self/mountinfo", MI_V1);
    fake_file("/proc/self/cgroup", CG_V1);
}

static void test_list(void)
{
    uint64_t n;
    CHECK(ch_cpu_list_count("0-2,5\n", &n) == CH_OK && n == 4);
    CHECK(ch_cpu_list_count("0", &n) == CH_OK && n == 1);
    CHECK(ch_cpu_list_count("0-63", &n) == CH_OK && n == 64);
    CHECK(ch_cpu_list_count("1,3,5-7", &n) == CH_OK && n == 5);
    CHECK(ch_cpu_list_count("", &n) == CH_ERR_FORMAT);
    CHECK(ch_cpu_list_count("\n", &n) == CH_ERR_FORMAT);
    CHECK(ch_cpu_list_count("3-1", &n) == CH_ERR_FORMAT);
    CHECK(ch_cpu_list_count("0-", &n) == CH_ERR_FORMAT);
    CHECK(ch_cpu_list_count("0,,1", &n) == CH_ERR_FORMAT);
    CHECK(ch_cpu_list_count("a", &n) == CH_ERR_FORMAT);
    CHECK(ch_cpu_list_count("1,", &n) == CH_ERR_FORMAT);
}

static void test_parse_max(void)
{
    bool lim;
    uint64_t n;
    CHECK(ch_cpu_parse_max("150000 100000", &lim, &n) == CH_OK && lim && n == 2);
    CHECK(ch_cpu_parse_max("100000 100000", &lim, &n) == CH_OK && lim && n == 1);
    CHECK(ch_cpu_parse_max("30000 100000", &lim, &n) == CH_OK && lim && n == 1);
    CHECK(ch_cpu_parse_max("max 100000", &lim, &n) == CH_OK && !lim);
    CHECK(ch_cpu_parse_max("150000 0", &lim, &n) == CH_ERR_FORMAT);
    CHECK(ch_cpu_parse_max("0 100000", &lim, &n) == CH_ERR_FORMAT);
    CHECK(ch_cpu_parse_max("-5 100000", &lim, &n) == CH_ERR_FORMAT);
    CHECK(ch_cpu_parse_max("150000", &lim, &n) == CH_ERR_FORMAT);
    CHECK(ch_cpu_parse_max("x y", &lim, &n) == CH_ERR_FORMAT);
}

static void test_os(void)
{
    fake_new();
    uint64_t v;
    CHECK(ch_cpu_limit(fake_root, 0, &v) == CH_ERR_IO);
    CHECK(ch_cpu_limit(fake_root, -1, &v) == CH_ERR_IO);
    CHECK(ch_cpu_os_count() > 0);
    // F-11, F-12: no cgroup at all
    CHECK(limit() == (uint64_t)OS);
    // no controller line
    fake_file("/proc/self/mountinfo", MI_V2);
    fake_file("/proc/self/cgroup", "1:name=systemd:/\n");
    CHECK(limit() == (uint64_t)OS);
}

static void test_v2(void)
{
    // F-09: quota 150000 100000 -> 2
    v2("0::/\n");
    fake_file("/sys/fs/cgroup/cpu.max", "150000 100000\n");
    CHECK(limit() == 2);

    // max
    fake_file("/sys/fs/cgroup/cpu.max", "max 100000\n");
    CHECK(limit() == (uint64_t)OS);

    // quota below one CPU -> 1
    fake_file("/sys/fs/cgroup/cpu.max", "10000 100000\n");
    CHECK(limit() == 1);

    // stricter parent
    v2("0::/a/b\n");
    fake_file("/sys/fs/cgroup/a/b/cpu.max", "800000 100000\n");
    fake_file("/sys/fs/cgroup/a/cpu.max", "300000 100000\n");
    CHECK(limit() == 3);

    // parent with a different period: 2.5 CPUs (250000/100000) vs 3 CPUs (150000/50000)
    fake_file("/sys/fs/cgroup/a/b/cpu.max", "150000 50000\n");
    fake_file("/sys/fs/cgroup/a/cpu.max", "250000 100000\n");
    CHECK(limit() == 3);

    // cpuset
    v2("0::/\n");
    fake_file("/sys/fs/cgroup/cpuset.cpus.effective", "0-2,5\n");
    CHECK(limit() == 4);

    // quota and cpuset together: smaller wins
    fake_file("/sys/fs/cgroup/cpu.max", "150000 100000\n");
    CHECK(limit() == 2);
    fake_file("/sys/fs/cgroup/cpuset.cpus.effective", "0\n");
    CHECK(limit() == 1);

    // cpuset larger than the OS count -> OS count
    fake_file("/sys/fs/cgroup/cpu.max", "max 100000\n");
    fake_file("/sys/fs/cgroup/cpuset.cpus.effective", "0-63\n");
    CHECK(limit() == (uint64_t)OS);

    // malformed files are ignored, the other limit still applies (SPEC §7)
    fake_file("/sys/fs/cgroup/cpu.max", "garbage\n");
    fake_file("/sys/fs/cgroup/cpuset.cpus.effective", "0-1\n");
    CHECK(limit() == 2);
    fake_file("/sys/fs/cgroup/cpu.max", "300000 100000\n");
    fake_file("/sys/fs/cgroup/cpuset.cpus.effective", "zz\n");
    CHECK(limit() == 3);
    fake_file("/sys/fs/cgroup/cpu.max", "150000 0\n");
    fake_file("/sys/fs/cgroup/cpuset.cpus.effective", "\n");
    CHECK(limit() == (uint64_t)OS);
    fake_file("/sys/fs/cgroup/cpu.max", "0 100000\n");
    CHECK(limit() == (uint64_t)OS);
    fake_file("/sys/fs/cgroup/cpu.max", "-2 100000\n");
    CHECK(limit() == (uint64_t)OS);

    // cpu.shares / cpu.weight are not limits
    v2("0::/\n");
    fake_file("/sys/fs/cgroup/cpu.weight", "1\n");
    CHECK(limit() == (uint64_t)OS);
}

static void test_v1(void)
{
    // F-10: quota at <mount>/ (path not visible)
    v1();
    fake_file("/sys/fs/cgroup/cpu,cpuacct/cpu.cfs_quota_us", "150000\n");
    fake_file("/sys/fs/cgroup/cpu,cpuacct/cpu.cfs_period_us", "100000\n");
    CHECK(limit() == 2);

    // -1 = no quota
    fake_file("/sys/fs/cgroup/cpu,cpuacct/cpu.cfs_quota_us", "-1\n");
    CHECK(limit() == (uint64_t)OS);

    // malformed: other negative quota, period 0
    fake_file("/sys/fs/cgroup/cpu,cpuacct/cpu.cfs_quota_us", "-7\n");
    CHECK(limit() == (uint64_t)OS);
    fake_file("/sys/fs/cgroup/cpu,cpuacct/cpu.cfs_quota_us", "150000\n");
    fake_file("/sys/fs/cgroup/cpu,cpuacct/cpu.cfs_period_us", "0\n");
    CHECK(limit() == (uint64_t)OS);

    // cpuset: cpuset.effective_cpus preferred
    v1();
    fake_file("/sys/fs/cgroup/cpuset/cpuset.cpus", "0-7\n");
    CHECK(limit() == 8);
    fake_file("/sys/fs/cgroup/cpuset/cpuset.effective_cpus", "0-2\n");
    CHECK(limit() == 3);

    // quota and cpuset together, quota below one CPU
    fake_file("/sys/fs/cgroup/cpu,cpuacct/cpu.cfs_quota_us", "20000\n");
    fake_file("/sys/fs/cgroup/cpu,cpuacct/cpu.cfs_period_us", "100000\n");
    CHECK(limit() == 1);

    // files at <mount>/<path> win over <mount>/
    fake_new();
    fake_file("/proc/self/mountinfo",
              "4 1 0:31 / /sys/fs/cgroup/cpu,cpuacct rw - cgroup cgroup rw,cpu,cpuacct\n");
    fake_file("/proc/self/cgroup", "4:cpu,cpuacct:/docker/abc\n");
    fake_file("/sys/fs/cgroup/cpu,cpuacct/docker/abc/cpu.cfs_quota_us", "400000\n");
    fake_file("/sys/fs/cgroup/cpu,cpuacct/docker/abc/cpu.cfs_period_us", "100000\n");
    fake_file("/sys/fs/cgroup/cpu,cpuacct/cpu.cfs_quota_us", "-1\n");
    fake_file("/sys/fs/cgroup/cpu,cpuacct/cpu.cfs_period_us", "100000\n");
    CHECK(limit() == 4);
}

static void test_hybrid(void)
{
    // cpu on v1, cpuset only on v2
    fake_new();
    fake_file("/proc/self/mountinfo",
              "2 1 0:28 / /sys/fs/cgroup/unified rw - cgroup2 cgroup2 rw\n"
              "4 1 0:31 / /sys/fs/cgroup/cpu rw - cgroup cgroup rw,cpu,cpuacct\n");
    fake_file("/proc/self/cgroup", "0::/x\n4:cpu,cpuacct:/x\n");
    fake_file("/sys/fs/cgroup/cpu/x/cpu.cfs_quota_us", "500000\n");
    fake_file("/sys/fs/cgroup/cpu/x/cpu.cfs_period_us", "100000\n");
    fake_file("/sys/fs/cgroup/unified/x/cpuset.cpus.effective", "0-5\n");
    CHECK(limit() == 5);
}

int main(void)
{
    test_list();
    test_parse_max();
    test_os();
    test_v2();
    test_v1();
    test_hybrid();
    return fake_finish("test_cpu");
}
