// Tests for --read-only-root (SPEC §4.5, F-22 .. F-24, §8) against fake mountinfo files.

#include "fakefs.h"

#include "rootfs.h"

static ch_status ro_of(const char *mountinfo, bool *ro)
{
    fake_new();
    fake_file("/proc/self/mountinfo", mountinfo);
    return ch_read_only_root(fake_root, ro);
}

static void test_rootfs(void)
{
    bool ro = false;

    // ro in the per-mount options (docker run --read-only)
    CHECK(ro_of("1 0 0:44 / / ro,relatime - overlay overlay rw,lowerdir=/a\n", &ro) == CH_OK && ro);

    // ro only in the superblock options
    CHECK(ro_of("1 0 8:1 / / rw,relatime - ext4 /dev/sda1 ro\n", &ro) == CH_OK && ro);

    // writable
    CHECK(ro_of("1 0 0:44 / / rw,relatime - overlay overlay rw\n", &ro) == CH_OK && !ro);

    // stacked mounts at /: the last one wins
    CHECK(ro_of("1 0 8:1 / / ro - ext4 /dev/sda1 ro\n"
                "2 1 0:44 / / rw - overlay overlay rw\n", &ro) == CH_OK && !ro);
    CHECK(ro_of("1 0 8:1 / / rw - ext4 /dev/sda1 rw\n"
                "2 1 0:44 / / ro - overlay overlay rw\n", &ro) == CH_OK && ro);

    // errors=remount-ro does not count
    CHECK(ro_of("1 0 8:1 / / rw,relatime shared:1 - ext4 /dev/sda1 rw,errors=remount-ro\n", &ro)
          == CH_OK && !ro);

    // F-24: read-only volume below a writable /
    CHECK(ro_of("1 0 0:44 / / rw - overlay overlay rw\n"
                "2 1 8:1 /host /data ro - ext4 /dev/sda1 ro\n", &ro) == CH_OK && !ro);
    // and writable tmpfs / volumes below a read-only /
    CHECK(ro_of("1 0 0:44 / / ro - overlay overlay rw\n"
                "2 1 0:50 / /tmp rw - tmpfs tmpfs rw\n"
                "3 1 8:1 /host /data rw - ext4 /dev/sda1 rw\n", &ro) == CH_OK && ro);

    // no mount at / -> error (exit 3)
    CHECK(ro_of("2 1 0:50 / /tmp rw - tmpfs tmpfs rw\n", &ro) == CH_ERR_FORMAT);
    CHECK(ro_of("", &ro) == CH_ERR_FORMAT);

    // missing mountinfo -> error (exit 3)
    fake_new();
    CHECK(ch_read_only_root(fake_root, &ro) == CH_ERR_NOENT);
}

int main(void)
{
    test_rootfs();
    return fake_finish("test_rootfs");
}
