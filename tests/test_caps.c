// Tests for --caps / --cap-<name> (SPEC §4.3, F-13 .. F-17, §8).
// CLI-level behavior (exit codes, output lines, combinations) is in tests/smoke.sh.

#include "fakefs.h"

#include "caps.h"

static const char *const table[] = {
    "CHOWN", "DAC_OVERRIDE", "DAC_READ_SEARCH", "FOWNER", "FSETID", "KILL", "SETGID",
    "SETUID", "SETPCAP", "LINUX_IMMUTABLE", "NET_BIND_SERVICE", "NET_BROADCAST",
    "NET_ADMIN", "NET_RAW", "IPC_LOCK", "IPC_OWNER", "SYS_MODULE", "SYS_RAWIO",
    "SYS_CHROOT", "SYS_PTRACE", "SYS_PACCT", "SYS_ADMIN", "SYS_BOOT", "SYS_NICE",
    "SYS_RESOURCE", "SYS_TIME", "SYS_TTY_CONFIG", "MKNOD", "LEASE", "AUDIT_WRITE",
    "AUDIT_CONTROL", "SETFCAP", "MAC_OVERRIDE", "MAC_ADMIN", "SYSLOG", "WAKE_ALARM",
    "BLOCK_SUSPEND", "AUDIT_READ", "PERFMON", "BPF", "CHECKPOINT_RESTORE",
};

static void test_names(void)
{
    // every name in the SPEC §4.3 table, both directions
    for (int i = 0; i <= CH_CAP_LAST_KNOWN; i++) {
        CHECK(strcmp(ch_cap_name(i), table[i]) == 0);
        CHECK(ch_cap_lookup(table[i]) == i);
        char buf[64];
        snprintf(buf, sizeof buf, "cap_%s", table[i]);
        for (char *p = buf; *p; p++)
            if (*p >= 'A' && *p <= 'Z')
                *p = (char)(*p - 'A' + 'a');
        CHECK(ch_cap_lookup(buf) == i);
    }
    CHECK(ch_cap_name(41) == nullptr);
    CHECK(ch_cap_name(-1) == nullptr);

    // F-15
    CHECK(ch_cap_lookup("net_admin") == 12);
    CHECK(ch_cap_lookup("NET_ADMIN") == 12);
    CHECK(ch_cap_lookup("cap_net_admin") == 12);
    CHECK(ch_cap_lookup("CAP_NET_ADMIN") == 12);
    CHECK(ch_cap_lookup("Cap_Net_Admin") == 12);
    // F-16
    CHECK(ch_cap_lookup("") == -1);
    CHECK(ch_cap_lookup("cap_") == -1);
    CHECK(ch_cap_lookup("net_admins") == -1);
    CHECK(ch_cap_lookup("net") == -1);
    CHECK(ch_cap_lookup("12") == -1);
    CHECK(ch_cap_lookup("cap_cap_chown") == -1);
}

static void test_masks(void)
{
    uint64_t m;
    // Docker's default set
    CHECK(ch_caps_parse("CapEff:\t00000000a80425fb\n", "CapEff", &m) == CH_OK);
    CHECK(m == 0xa80425fbu);
    int defaults[] = { 0, 1, 3, 4, 5, 6, 7, 8, 10, 13, 18, 27, 29, 31 };
    uint64_t want = 0;
    for (size_t i = 0; i < sizeof defaults / sizeof defaults[0]; i++)
        want |= UINT64_C(1) << defaults[i];
    CHECK(m == want);
    // empty and full
    CHECK(ch_caps_parse("CapEff:\t0000000000000000\n", "CapEff", &m) == CH_OK && m == 0);
    CHECK(ch_caps_parse("CapEff:\t000001ffffffffff\n", "CapEff", &m) == CH_OK
          && m == (UINT64_C(1) << 41) - 1);
    // unknown bit above 40
    CHECK(ch_caps_parse("CapEff:\t0000040000000000\n", "CapEff", &m) == CH_OK
          && m == UINT64_C(1) << 42);
    // only the requested line
    CHECK(ch_caps_parse("CapBnd:\t1\nCapEff:\t2\n", "CapEff", &m) == CH_OK && m == 2);
    // missing or malformed
    CHECK(ch_caps_parse("CapPrm:\t0\n", "CapEff", &m) == CH_ERR_FORMAT);
    CHECK(ch_caps_parse("CapEff:\tzz\n", "CapEff", &m) == CH_ERR_FORMAT);
    CHECK(ch_caps_parse("CapEff:\t\n", "CapEff", &m) == CH_ERR_FORMAT);
    CHECK(ch_caps_parse("CapEff:\t11111111111111111\n", "CapEff", &m) == CH_ERR_FORMAT);

    fake_new();
    CHECK(ch_caps_read(fake_root, "CapEff", &m) == CH_ERR_NOENT);
    fake_file("/proc/self/status", "Name:\tx\nCapEff:\t0000000000003000\n");
    CHECK(ch_caps_read(fake_root, "CapEff", &m) == CH_OK && m == 0x3000);
}

int main(void)
{
    test_names();
    test_masks();
    return fake_finish("test_caps");
}
