/*
 * abi_import_probe.c — Import Table Probe qualification application.
 *
 * Exercises every published import slot with a safe call: required v1 calls
 * run for real, optional calls are skipped when their capability bit is
 * clear, and error paths are probed with invalid arguments. It exists to
 * catch a loader that publishes a slot it does not implement, or that
 * changes a return convention.
 */

#include "mapp.h"
#include "probe_util.h"


static void pass(const mapp_api_t *api, const char *name) {
    api->display_print("ok   ");
    api->display_print(name);
    api->display_print("\n");
}

static void fail(const mapp_api_t *api, const char *name) {
    api->display_print("FAIL ");
    api->display_print(name);
    api->display_print("\n");
}

int32_t mapp_main(const mapp_api_t *api, int32_t argc, char **argv) {
    (void)argc;
    (void)argv;
    if (!api || api->version < MAPP_API_VERSION_MIN || api->size < sizeof(mapp_api_t))
        return -1;

    api->display_clear();
    api->display_print("Import Table Probe\n");

    /* Required v1 calls: they must exist and must not corrupt anything. */
    if (api->display_clear && api->display_print && api->display_putc &&
        api->display_columns && api->display_rows)
        pass(api, "display");
    else
        fail(api, "display");

    if (api->timer_millis) {
        api->timer_millis();
        pass(api, "timer");
    } else {
        fail(api, "timer");
    }

    if (api->keyboard_try_read) {
        api->keyboard_try_read(); /* non-blocking; no key required */
        pass(api, "keyboard");
    } else {
        fail(api, "keyboard");
    }

    /* Filesystem error paths: no card access is required for these. */
    if (api->file_open && api->file_close && api->file_read) {
        int32_t handle = api->file_open("", MAPP_FILE_READ);
        if (handle < 0) {
            pass(api, "file-open-invalid");
        } else {
            (void)api->file_close(handle);
            api->display_print("note  file-open-invalid returned a handle\n");
        }
        if (api->file_read(-1, NULL, 0) < 0 || api->file_close(-1) < 0)
            pass(api, "file-errors");
        else
            api->display_print("note  file error paths returned success\n");
    } else {
        fail(api, "files");
    }

    /* Optional services must be tested for before use. */
    if (api->yield) { api->yield(); pass(api, "yield"); }
    else api->display_print("skip  yield\n");

    if (api->audio_tone) { api->audio_stop(); pass(api, "audio"); }
    else api->display_print("skip  audio\n");

    if (api->capabilities) {
        uint32_t caps = api->capabilities();
        if ((caps & MAPP_CAP_GFX) && api->gfx_create && api->gfx_destroy) {
            void *surface = api->gfx_create(8, 8);
            if (surface) {
                api->gfx_clear(surface, 0);
                api->gfx_destroy(surface);
                pass(api, "gfx");
            } else {
                api->display_print("skip  gfx (no arena)\n");
            }
        } else {
            api->display_print("skip  gfx\n");
        }
    }

    api->display_print("Done. Press any key.\n");
    (void)api->keyboard_read();
    return 0;
}
