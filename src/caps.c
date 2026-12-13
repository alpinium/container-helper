// caps: capability names and the CapEff / CapBnd masks (SPEC §4.3, F-13 .. F-17).
// Design: docs/DESIGN.md, section "Module caps".

#include "caps.h"

#include <stdlib.h>
#include <string.h>

// include/uapi/linux/capability.h
static const char *const names[] = {
    "CHOWN", "DAC_OVERRIDE", "DAC_READ_SEARCH", "FOWNER", "FSETID", "KILL", "SETGID",
    "SETUID", "SETPCAP", "LINUX_IMMUTABLE", "NET_BIND_SERVICE", "NET_BROADCAST",
    "NET_ADMIN", "NET_RAW", "IPC_LOCK", "IPC_OWNER", "SYS_MODULE", "SYS_RAWIO",
    "SYS_CHROOT", "SYS_PTRACE", "SYS_PACCT", "SYS_ADMIN", "SYS_BOOT", "SYS_NICE",
    "SYS_RESOURCE", "SYS_TIME", "SYS_TTY_CONFIG", "MKNOD", "LEASE", "AUDIT_WRITE",
    "AUDIT_CONTROL", "SETFCAP", "MAC_OVERRIDE", "MAC_ADMIN", "SYSLOG", "WAKE_ALARM",
    "BLOCK_SUSPEND", "AUDIT_READ", "PERFMON", "BPF", "CHECKPOINT_RESTORE",
};
static_assert(sizeof names / sizeof names[0] == CH_CAP_LAST_KNOWN + 1);

const char *ch_cap_name(int n)
{
    if (n < 0 || n > CH_CAP_LAST_KNOWN)
        return nullptr;
    return names[n];
}

static char upper(char c)
{
    return c >= 'a' && c <= 'z' ? (char)(c - 'a' + 'A') : c;
}

static bool ieq(const char *a, const char *b)
{
    for (; *a != '\0' && *b != '\0'; a++, b++) {
        if (upper(*a) != upper(*b))
            return false;
    }
    return *a == *b;
}

int ch_cap_lookup(const char *name)
{
    if (name == nullptr)
        return -1;
    if (upper(name[0]) == 'C' && upper(name[1]) == 'A' && upper(name[2]) == 'P' && name[3] == '_')
        name += 4;
    for (int i = 0; i <= CH_CAP_LAST_KNOWN; i++) {
        if (ieq(name, names[i]))
            return i;
    }
    return -1;
}

ch_status ch_caps_parse(const char *status_text, const char *key, uint64_t *mask)
{
    size_t len;
    const char *v = ch_status_value(status_text, key, &len);
    if (v == nullptr)
        return CH_ERR_FORMAT;
    uint64_t m;
    if (ch_parse_hex64(v, len, &m) != CH_OK)
        return CH_ERR_FORMAT;
    *mask = m;
    return CH_OK;
}

ch_status ch_caps_read(const char *root, const char *key, uint64_t *mask)
{
    char *text;
    ch_status st = ch_read_file(root, "/proc/self/status", &text, nullptr);
    if (st != CH_OK)
        return st;
    st = ch_caps_parse(text, key, mask);
    free(text);
    return st;
}
