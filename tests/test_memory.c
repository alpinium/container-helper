// Tests for --memory-limit (SPEC §4.1, F-03 .. F-07, §8) against fake file trees.

#include "fakefs.h"

#include "memory.h"

constexpr uint64_t MEMTOTAL = UINT64_C(16384) * 1024 * 1024; // 16 GiB

static const char MEMINFO[] = "MemTotal:       16777216 kB\nMemFree:  1000 kB\n";

static const char MI_V2[] =
    "1 0 8:1 / / rw - ext4 /dev/sda1 rw\n"
    "2 1 0:28 / /sys/fs/cgroup ro,nosuid - cgroup2 cgroup rw,nsdelegate\n";

// v1 inside a container without cgroupns: mount root and path are the host path.
static const char MI_V1[] =
    "1 0 8:1 / / rw - ext4 /dev/sda1 rw\n"
    "3 1 0:30 /docker/abc /sys/fs/cgroup/memory ro - cgroup cgroup rw,memory\n"
    "4 1 0:31 /docker/abc /sys/fs/cgroup/cpu,cpuacct ro - cgroup cgroup rw,cpu,cpuacct\n";

static uint64_t limit(void)
{
    uint64_t v = 0;
    CHECK(ch_memory_limit(fake_root, &v) == CH_OK);
    return v;
}

static void v2(const char *cgroup_line)
{
    fake_new();
    fake_file("/proc/meminfo", MEMINFO);
    fake_file("/proc/self/mountinfo", MI_V2);
    fake_file("/proc/self/cgroup", cgroup_line);
}

static void test_memtotal(void)
{
    fake_new();
    uint64_t v;
    CHECK(ch_memory_total(fake_root, &v) == CH_ERR_NOENT);
    CHECK(ch_memory_limit(fake_root, &v) == CH_ERR_NOENT);
    fake_file("/proc/meminfo", MEMINFO);
    CHECK(ch_memory_total(fake_root, &v) == CH_OK && v == MEMTOTAL);
    fake_file("/proc/meminfo", "MemFree: 5 kB\n");
    CHECK(ch_memory_limit(fake_root, &v) == CH_ERR_FORMAT);
    fake_file("/proc/meminfo", "MemTotal: abc kB\n");
    CHECK(ch_memory_limit(fake_root, &v) == CH_ERR_FORMAT);
    fake_file("/proc/meminfo", "MemTotal: 100 MB\n");
    CHECK(ch_memory_limit(fake_root, &v) == CH_ERR_FORMAT);
    fake_file("/proc/meminfo", "MemTotal: 0 kB\n");
    CHECK(ch_memory_limit(fake_root, &v) == CH_ERR_FORMAT);
    fake_file("/proc/meminfo", "MemTotal: 18446744073709551615 kB\n");
    CHECK(ch_memory_limit(fake_root, &v) == CH_ERR_FORMAT);
}

static void test_no_cgroup(void)
{
    // F-06, F-07: no /proc/self/cgroup, no mountinfo
    fake_new();
    fake_file("/proc/meminfo", MEMINFO);
    CHECK(limit() == MEMTOTAL);
    // cgroup file present but no v1 memory line and no 0:: line
    fake_file("/proc/self/mountinfo", MI_V2);
    fake_file("/proc/self/cgroup", "1:name=systemd:/\n");
    CHECK(limit() == MEMTOTAL);
    // 0:: line, but no cgroup2 mount
    fake_file("/proc/self/mountinfo", "1 0 8:1 / / rw - ext4 /dev/sda1 rw\n");
    fake_file("/proc/self/cgroup", "0::/\n");
    CHECK(limit() == MEMTOTAL);
}

static void test_v2(void)
{
    // F-04: limit (docker --memory=512m with cgroupns: path "/")
    v2("0::/\n");
    fake_file("/sys/fs/cgroup/memory.max", "536870912\n");
    CHECK(limit() == 536870912u);

    // max
    fake_file("/sys/fs/cgroup/memory.max", "max\n");
    CHECK(limit() == MEMTOTAL);

    // stricter parent
    v2("0::/a/b\n");
    fake_file("/sys/fs/cgroup/a/b/memory.max", "1073741824\n");
    fake_file("/sys/fs/cgroup/a/memory.max", "268435456\n");
    fake_file("/sys/fs/cgroup/memory.max", "max\n");
    CHECK(limit() == 268435456u);

    // own cgroup stricter than the parent, root without memory.max
    v2("0::/a/b\n");
    fake_file("/sys/fs/cgroup/a/b/memory.max", "1000\n");
    fake_file("/sys/fs/cgroup/a/memory.max", "max\n");
    CHECK(limit() == 1000u);

    // limit above MemTotal -> MemTotal
    v2("0::/\n");
    fake_file("/sys/fs/cgroup/memory.max", "99999999999999999\n");
    CHECK(limit() == MEMTOTAL);

    // does not fit into 64 bits -> no limit (SPEC §7)
    fake_file("/sys/fs/cgroup/memory.max", "999999999999999999999999\n");
    CHECK(limit() == MEMTOTAL);

    // malformed -> MemTotal, exit 0 (SPEC §7)
    fake_file("/sys/fs/cgroup/memory.max", "lots\n");
    CHECK(limit() == MEMTOTAL);

    // missing memory.max -> MemTotal
    v2("0::/\n");
    CHECK(limit() == MEMTOTAL);

    // path not visible in the mount (no cgroupns) -> read at the mount root
    v2("0::/system.slice/docker-abc.scope\n");
    fake_file("/sys/fs/cgroup/memory.max", "4096\n");
    CHECK(limit() == 4096u);
}

static void test_v1(void)
{
    // F-05: limit at <mount>/ (path is the host path, not visible in the container)
    fake_new();
    fake_file("/proc/meminfo", MEMINFO);
    fake_file("/proc/self/mountinfo", MI_V1);
    fake_file("/proc/self/cgroup", "12:memory:/docker/abc\n4:cpu,cpuacct:/docker/abc\n");
    fake_file("/sys/fs/cgroup/memory/memory.limit_in_bytes", "536870912\n");
    CHECK(limit() == 536870912u);

    // unlimited: LONG_MAX rounded down to the page size
    fake_file("/sys/fs/cgroup/memory/memory.limit_in_bytes", "9223372036854771712\n");
    CHECK(limit() == MEMTOTAL);

    // file at <mount>/<path> (mount root "/", host view)
    fake_new();
    fake_file("/proc/meminfo", MEMINFO);
    fake_file("/proc/self/mountinfo",
              "3 1 0:30 / /sys/fs/cgroup/memory rw - cgroup cgroup rw,memory\n");
    fake_file("/proc/self/cgroup", "5:memory:/docker/abc\n");
    fake_file("/sys/fs/cgroup/memory/docker/abc/memory.limit_in_bytes", "1048576\n");
    fake_file("/sys/fs/cgroup/memory/memory.limit_in_bytes", "9223372036854771712\n");
    CHECK(limit() == 1048576u);

    // malformed -> MemTotal
    fake_file("/sys/fs/cgroup/memory/docker/abc/memory.limit_in_bytes", "-5\n");
    CHECK(limit() == MEMTOTAL);

    // memory controller line but no v1 mount -> MemTotal
    fake_file("/proc/self/mountinfo", "1 0 8:1 / / rw - ext4 /dev/sda1 rw\n");
    CHECK(limit() == MEMTOTAL);
}

static void test_hybrid(void)
{
    // hybrid: v1 memory hierarchy wins over the 0:: line
    fake_new();
    fake_file("/proc/meminfo", MEMINFO);
    fake_file("/proc/self/mountinfo",
              "2 1 0:28 / /sys/fs/cgroup/unified rw - cgroup2 cgroup2 rw\n"
              "3 1 0:30 / /sys/fs/cgroup/memory rw - cgroup cgroup rw,memory\n");
    fake_file("/proc/self/cgroup", "0::/x\n7:memory:/x\n1:name=systemd:/x\n");
    fake_file("/sys/fs/cgroup/memory/x/memory.limit_in_bytes", "2097152\n");
    fake_file("/sys/fs/cgroup/unified/x/memory.max", "1024\n");
    CHECK(limit() == 2097152u);
}

int main(void)
{
    test_memtotal();
    test_no_cgroup();
    test_v2();
    test_v1();
    test_hybrid();
    return fake_finish("test_memory");
}
