#ifndef CONTAINER_HELPER_CAPS_H
#define CONTAINER_HELPER_CAPS_H

/*
 * caps: --caps and --cap-<name> (SPEC §4.3, F-13 .. F-17).
 * Design: docs/DESIGN.md, section "Module caps".
 */

#include "procfs.h"

/* Highest capability number with a name in SPEC §4.3 (CHECKPOINT_RESTORE). */
constexpr int CH_CAP_LAST_KNOWN = 40;

/* Docker name of capability `n` (upper case, no CAP_), or nullptr if it has none. */
[[nodiscard]] const char *ch_cap_name(int n);

/*
 * Capability number for a name, case-insensitive, with or without "CAP_" (F-15),
 * or -1 if the name is unknown (F-16).
 */
[[nodiscard]] int ch_cap_lookup(const char *name);

/*
 * Read the 64-bit mask of the line `key` ("CapEff", "CapBnd") from `root`/proc/self/status.
 * CH_ERR_NOENT / CH_ERR_IO if the file cannot be read, CH_ERR_FORMAT if the line is
 * missing or not a hexadecimal number of at most 64 bits.
 */
[[nodiscard]] ch_status ch_caps_read(const char *root, const char *key, uint64_t *mask);

/* Same, from an already read status text. */
[[nodiscard]] ch_status ch_caps_parse(const char *status_text, const char *key, uint64_t *mask);

#endif /* CONTAINER_HELPER_CAPS_H */
