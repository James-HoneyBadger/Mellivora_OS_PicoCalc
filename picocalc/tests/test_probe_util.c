/*
 * test_probe_util.c — tools/sdk/probe_util.h (division-free decimal printer)
 */

#include <stdint.h>
#include <string.h>

#include "../../tools/sdk/probe_util.h"
#include "test_util.h"

static char captured[16];
static int captured_len;

static void capture_print(const char *text) {
    size_t n = strlen(text);
    if ((size_t)captured_len + n >= sizeof captured) return;
    memcpy(captured + captured_len, text, n);
    captured_len += (int)n;
    captured[captured_len] = '\0';
}

void test_probe_util(void) {
    mapp_api_t api;
    memset(&api, 0, sizeof api);
    api.display_print = capture_print;

    static const uint32_t values[] = {0, 1, 9, 10, 128, 172, 8, 96, 164, 168, 4294967295u};
    static const char *expected[] = {"0", "1",  "9",   "10",  "128",       "172",
                                     "8", "96", "164", "168", "4294967295"};

    for (size_t i = 0; i < sizeof values / sizeof values[0]; i++) {
        captured_len = 0;
        captured[0] = '\0';
        probe_print_u32(&api, values[i]);
        CHECK_STR_EQ(captured, expected[i]);
    }
}
