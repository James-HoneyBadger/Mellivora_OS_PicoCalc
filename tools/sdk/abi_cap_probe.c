/*
 * abi_cap_probe.c — Capability Probe qualification application.
 *
 * Enumerates the MAPP_CAP_* bits the running loader reports and checks that
 * optional entries are actually present before calling them. A v2+ header can
 * declare capabilities required; this app demonstrates how an app discovers
 * the same information at run time.
 */

#include "mapp.h"
#include "probe_util.h"


static void report(const mapp_api_t *api, uint32_t bit, const char *name) {
    api->display_print(name);
    api->display_print(": ");
    api->display_print((bit & api->capabilities()) ? "yes\n" : "no\n");
}

int32_t mapp_main(const mapp_api_t *api, int32_t argc, char **argv) {
    (void)argc;
    (void)argv;
    if (!api || api->version < MAPP_API_VERSION_MIN || api->size < sizeof(mapp_api_t))
        return -1;
    if (!api->capabilities) return -1;

    api->display_clear();
    api->display_print("Capability Probe\n");
    report(api, MAPP_CAP_DISPLAY, "display  ");
    report(api, MAPP_CAP_FILES, "files    ");
    report(api, MAPP_CAP_KEYS, "keys     ");
    report(api, MAPP_CAP_NETWORK, "network  ");
    report(api, MAPP_CAP_TIMER, "timer    ");
    report(api, MAPP_CAP_GFX, "gfx      ");
    report(api, MAPP_CAP_AUDIO, "audio    ");
    report(api, MAPP_CAP_YIELD, "yield    ");
    report(api, MAPP_CAP_AUDIO_MIXER, "mixer    ");

    api->display_print("Press any key.\n");
    (void)api->keyboard_read();
    return 0;
}
