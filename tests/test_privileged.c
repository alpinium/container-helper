// Tests for --privileged (SPEC §4.4, F-18 .. F-21, §8) against fake file trees.

#include "fakefs.h"

#include "privileged.h"

static const char STATUS_PRIV[] =
    "Name:\tch\nCapEff:\t0000000000000000\nCapBnd:\t000001ffffffffff\nSeccomp:\t0\n";

static const char MI_PRIV[] =
    "1 0 0:44 / / rw - overlay overlay rw\n"
    "2 1 0:73 / /proc rw - proc proc rw\n"
    "3 1 0:76 / /sys rw,nosuid - sysfs sysfs rw\n";

// A default Docker container (cgroup v2 host)
static const char MI_DEFAULT[] =
    "1 0 0:44 / / rw - overlay overlay rw\n"
    "2 1 0:73 / /proc rw - proc proc rw\n"
    "3 1 0:76 / /sys ro,nosuid - sysfs sysfs ro\n"
    "4 2 0:73 /bus /proc/bus ro - proc proc rw\n"
    "5 2 0:73 /irq /proc/irq ro - proc proc rw\n"
    "6 2 0:73 /sys /proc/sys ro - proc proc rw\n"
    "7 2 0:73 /sysrq-trigger /proc/sysrq-trigger ro - proc proc rw\n"
    "8 2 0:74 /null /proc/kcore rw - tmpfs tmpfs rw\n"
    "9 2 0:74 /null /proc/keys rw - tmpfs tmpfs rw\n"
    "10 2 0:74 /null /proc/timer_list rw - tmpfs tmpfs rw\n";

static void priv_tree(void)
{
    fake_new();
    fake_file("/proc/self/status", STATUS_PRIV);
    fake_file("/proc/sys/kernel/cap_last_cap", "40\n");
    fake_file("/proc/self/mountinfo", MI_PRIV);
    fake_file("/proc/self/attr/current", "unconfined\n");
}

static bool priv(ch_privileged_checks *c)
{
    bool yes = true;
    CHECK(ch_privileged(fake_root, &yes, c) == CH_OK);
    return yes;
}

static void test_privileged_container(void)
{
    priv_tree();
    ch_privileged_checks c;
    CHECK(priv(&c));
    CHECK(c.all_caps && c.seccomp_off && c.unconfined && c.sys_writable && c.no_masked_proc);
    // AppArmor-specific interface present
    fake_file("/proc/self/attr/apparmor/current", "unconfined\n");
    CHECK(priv(nullptr));
}

static void test_default_container(void)
{
    fake_new();
    fake_file("/proc/self/status",
              "CapEff:\t00000000a80425fb\nCapBnd:\t00000000a80425fb\nSeccomp:\t2\n");
    fake_file("/proc/sys/kernel/cap_last_cap", "40\n");
    fake_file("/proc/self/mountinfo", MI_DEFAULT);
    fake_file("/proc/self/attr/current", "docker-default (enforce)\n");
    ch_privileged_checks c;
    CHECK(!priv(&c));
    CHECK(!c.all_caps && !c.seccomp_off && !c.unconfined && !c.sys_writable && !c.no_masked_proc);
}

static void test_cap_add_all_unconfined(void)
{
    // F-20: --cap-add=ALL --security-opt seccomp=unconfined --security-opt apparmor=unconfined
    fake_new();
    fake_file("/proc/self/status", STATUS_PRIV);
    fake_file("/proc/sys/kernel/cap_last_cap", "40\n");
    fake_file("/proc/self/mountinfo", MI_DEFAULT);
    fake_file("/proc/self/attr/current", "unconfined\n");
    ch_privileged_checks c;
    CHECK(!priv(&c));
    CHECK(c.all_caps && c.seccomp_off && c.unconfined && !c.sys_writable && !c.no_masked_proc);
}

static void test_each_check_alone(void)
{
    ch_privileged_checks c;

    // 1. a capability missing from the bounding set
    priv_tree();
    fake_file("/proc/self/status", "CapBnd:\t000001fffffffffe\nSeccomp:\t0\n");
    CHECK(!priv(&c) && !c.all_caps && c.seccomp_off);
    // cap_last_cap lower than the mask -> all bits up to it are set
    fake_file("/proc/sys/kernel/cap_last_cap", "40\n");
    fake_file("/proc/self/status", "CapBnd:\t000000ffffffffff\nSeccomp:\t0\n");
    CHECK(!priv(&c) && !c.all_caps);
    fake_file("/proc/sys/kernel/cap_last_cap", "39\n");
    CHECK(priv(&c));
    fake_file("/proc/sys/kernel/cap_last_cap", "63\n");
    fake_file("/proc/self/status", "CapBnd:\tffffffffffffffff\n");
    CHECK(priv(&c));

    // 2. seccomp filter
    priv_tree();
    fake_file("/proc/self/status", "CapBnd:\t000001ffffffffff\nSeccomp:\t2\n");
    CHECK(!priv(&c) && !c.seccomp_off && c.all_caps);
    // missing Seccomp: line -> passes
    fake_file("/proc/self/status", "CapBnd:\t000001ffffffffff\n");
    CHECK(priv(&c));

    // 3. AppArmor confined
    priv_tree();
    fake_file("/proc/self/attr/current", "docker-default (enforce)\n");
    CHECK(!priv(&c) && !c.unconfined);
    fake_file("/proc/self/attr/apparmor/current", "docker-default (enforce)\n");
    CHECK(!priv(&c) && !c.unconfined);
    // the AppArmor-specific file wins over another LSM's label in attr/current
    fake_file("/proc/self/attr/current", "system_u:system_r:spc_t:s0\n");
    fake_file("/proc/self/attr/apparmor/current", "unconfined\n");
    CHECK(priv(&c));
    // missing AppArmor file -> passes
    priv_tree();
    char p[512];
    snprintf(p, sizeof p, "%s/proc/self/attr/current", fake_root);
    CHECK(remove(p) == 0);
    CHECK(priv(&c) && c.unconfined);
    // AppArmor not enabled: the file cannot be read (here: a directory) -> passes
    fake_dir("/proc/self/attr/apparmor/current");
    fake_file("/proc/self/attr/current", "kernel\n");
    CHECK(priv(&c) && c.unconfined);

    // 4. /sys read-only
    priv_tree();
    fake_file("/proc/self/mountinfo",
              "1 0 0:44 / / rw - overlay overlay rw\n"
              "3 1 0:76 / /sys ro,nosuid - sysfs sysfs ro\n");
    CHECK(!priv(&c) && !c.sys_writable && c.no_masked_proc);
    // no /sys mount at all
    fake_file("/proc/self/mountinfo", "1 0 0:44 / / rw - overlay overlay rw\n");
    CHECK(!priv(&c) && !c.sys_writable);

    // 5. a masked /proc path, one at a time
    const char *masked[] = { "/proc/kcore", "/proc/keys", "/proc/timer_list", "/proc/sys",
                             "/proc/sysrq-trigger", "/proc/irq", "/proc/bus" };
    for (size_t i = 0; i < sizeof masked / sizeof masked[0]; i++) {
        priv_tree();
        char mi[1024];
        snprintf(mi, sizeof mi, "%s9 2 0:74 /null %s rw - tmpfs tmpfs rw\n", MI_PRIV, masked[i]);
        fake_file("/proc/self/mountinfo", mi);
        CHECK(!priv(&c) && !c.no_masked_proc && c.sys_writable);
    }
    // a mount at another /proc path does not count
    priv_tree();
    char mi[1024];
    snprintf(mi, sizeof mi, "%s9 2 0:74 / /proc/acpi ro - tmpfs tmpfs ro\n", MI_PRIV);
    fake_file("/proc/self/mountinfo", mi);
    CHECK(priv(&c));
}

static void test_errors(void)
{
    bool yes = true;
    // missing cap_last_cap -> error (exit 3)
    priv_tree();
    char p[512];
    snprintf(p, sizeof p, "%s/proc/sys/kernel/cap_last_cap", fake_root);
    CHECK(remove(p) == 0);
    CHECK(ch_privileged(fake_root, &yes, nullptr) == CH_ERR_NOENT && !yes);
    fake_file("/proc/sys/kernel/cap_last_cap", "x\n");
    CHECK(ch_privileged(fake_root, &yes, nullptr) == CH_ERR_FORMAT);
    fake_file("/proc/sys/kernel/cap_last_cap", "64\n");
    CHECK(ch_privileged(fake_root, &yes, nullptr) == CH_ERR_FORMAT);

    // missing or malformed CapBnd
    priv_tree();
    fake_file("/proc/self/status", "Seccomp:\t0\n");
    CHECK(ch_privileged(fake_root, &yes, nullptr) == CH_ERR_FORMAT);
    fake_file("/proc/self/status", "CapBnd:\tnope\n");
    CHECK(ch_privileged(fake_root, &yes, nullptr) == CH_ERR_FORMAT);
    snprintf(p, sizeof p, "%s/proc/self/status", fake_root);
    CHECK(remove(p) == 0);
    CHECK(ch_privileged(fake_root, &yes, nullptr) == CH_ERR_NOENT);

    // missing mountinfo
    priv_tree();
    snprintf(p, sizeof p, "%s/proc/self/mountinfo", fake_root);
    CHECK(remove(p) == 0);
    CHECK(ch_privileged(fake_root, &yes, nullptr) == CH_ERR_NOENT);
}

int main(void)
{
    test_privileged_container();
    test_default_container();
    test_cap_add_all_unconfined();
    test_each_check_alone();
    test_errors();
    return fake_finish("test_privileged");
}
