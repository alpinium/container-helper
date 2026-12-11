#include <stdio.h>
#include <string.h>

#include "version.h"

static int failures = 0;

#define CHECK(cond) do { \
    if (!(cond)) { \
        fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
        failures++; \
    } \
} while (0)

int main(void)
{
    CHECK(ch_version() != nullptr);
    CHECK(strcmp(ch_version(), CH_VERSION) == 0);

    if (failures == 0) {
        printf("OK\n");
    }
    return failures == 0 ? 0 : 1;
}
