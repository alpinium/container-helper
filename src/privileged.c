// privileged: --privileged (SPEC §4.4, F-18 .. F-21).
// Design: docs/DESIGN.md, section "Module privileged".

#include "privileged.h"

#include "caps.h"

#include <stdlib.h>
#include <string.h>

// SPEC §4.4 check 5
static const char *const masked_paths[] = {
    "/proc/kcore", "/proc/keys", "/proc/timer_list", "/proc/sys",
    "/proc/sysrq-trigger", "/proc/irq", "/proc/bus",
};

static bool apparmor_unconfined(const char *root)
{
    // Prefer the AppArmor-specific interface (Linux ≥ 5.8): /proc/self/attr/current
    // holds the label of whichever LSM is active (e.g. an SELinux context), which says
    // nothing about AppArmor. A read error there (EINVAL) means AppArmor is not active.
    char *s;
    ch_status st = ch_read_file(root, "/proc/self/attr/apparmor/current", &s, nullptr);
    if (st == CH_ERR_NOENT)
        st = ch_read_file(root, "/proc/self/attr/current", &s, nullptr);
    if (st == CH_ERR_NOMEM)
        return false;
    if (st != CH_OK)
        return true; // missing or AppArmor not enabled: the check passes
    ch_rtrim(s);
    bool ok = strcmp(s, "unconfined") == 0 || s[0] == '\0';
    free(s);
    return ok;
}

ch_status ch_privileged(const char *root, bool *privileged, ch_privileged_checks *checks)
{
    *privileged = false;
    char *status;
    ch_status st = ch_read_file(root, "/proc/self/status", &status, nullptr);
    if (st != CH_OK)
        return st;
    uint64_t bnd;
    st = ch_caps_parse(status, "CapBnd", &bnd);
    size_t slen;
    const char *sv = ch_status_value(status, "Seccomp", &slen);
    bool seccomp_off = sv == nullptr || (slen == 1 && sv[0] == '0');
    free(status);
    if (st != CH_OK)
        return st;

    char *last_text;
    st = ch_read_file(root, "/proc/sys/kernel/cap_last_cap", &last_text, nullptr);
    if (st != CH_OK)
        return st;
    ch_rtrim(last_text);
    uint64_t last;
    st = ch_parse_u64(last_text, strlen(last_text), &last);
    free(last_text);
    if (st != CH_OK)
        return CH_ERR_FORMAT;
    if (last > 63)
        return CH_ERR_FORMAT;

    ch_mountinfo mi;
    st = ch_mountinfo_load(root, &mi);
    if (st != CH_OK)
        return st;

    uint64_t want = last == 63 ? UINT64_MAX : (UINT64_C(1) << (last + 1)) - 1;
    ch_privileged_checks c = {
        .all_caps = (bnd & want) == want,
        .seccomp_off = seccomp_off,
        .unconfined = apparmor_unconfined(root),
        .no_masked_proc = true,
    };
    const ch_mount *sys = ch_mountinfo_find(&mi, "/sys");
    c.sys_writable = sys != nullptr && ch_opt_has(sys->opts, "rw");
    for (size_t i = 0; i < sizeof masked_paths / sizeof masked_paths[0]; i++) {
        if (ch_mountinfo_find(&mi, masked_paths[i]) != nullptr)
            c.no_masked_proc = false;
    }
    ch_mountinfo_free(&mi);

    *privileged = c.all_caps && c.seccomp_off && c.unconfined && c.sys_writable && c.no_masked_proc;
    if (checks != nullptr)
        *checks = c;
    return CH_OK;
}
