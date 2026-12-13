// rootfs: --read-only-root (SPEC §4.5, F-22 .. F-24).
// Design: docs/DESIGN.md, section "Module rootfs".

#include "rootfs.h"

ch_status ch_read_only_root_mi(const ch_mountinfo *mi, bool *read_only)
{
    const ch_mount *m = ch_mountinfo_find(mi, "/");
    if (m == nullptr)
        return CH_ERR_FORMAT;
    *read_only = ch_opt_has(m->opts, "ro") || ch_opt_has(m->super_opts, "ro");
    return CH_OK;
}

ch_status ch_read_only_root(const char *root, bool *read_only)
{
    ch_mountinfo mi;
    ch_status st = ch_mountinfo_load(root, &mi);
    if (st != CH_OK)
        return st;
    st = ch_read_only_root_mi(&mi, read_only);
    ch_mountinfo_free(&mi);
    return st;
}
