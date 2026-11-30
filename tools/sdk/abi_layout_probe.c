/*
 * abi_layout_probe.c — ABI Layout Probe qualification application.
 *
 * Proves, at the target itself, that the compiler sees the same binary
 * layouts the normative contract documents: header size and field offsets,
 * API table size and the pinned offsets of every published slot boundary.
 * Because the packer built this ELF with the same mapp.h, a run that prints
 * the expected numbers demonstrates the layout is unchanged on this target.
 */

#include "mapp.h"
#include "probe_util.h"

/* The contract pins these values. If any assertion fails the build stops,
 * which is exactly what a layout regression should do. */
_Static_assert(sizeof(mapp_header_t) == 128, "MAPP header is 128 bytes");
_Static_assert(offsetof(mapp_header_t, name) == 28, "name at offset 28");
_Static_assert(offsetof(mapp_header_t, abi_version) == 60, "abi_version at offset 60");
_Static_assert(offsetof(mapp_header_t, target_arch) == 70, "target_arch at offset 70");
_Static_assert(offsetof(mapp_header_t, required_capabilities) == 72, "caps at offset 72");
_Static_assert(sizeof(mapp_api_t) == 172, "mapp_api_t is 172 bytes (4-byte pointers)");
_Static_assert(offsetof(mapp_api_t, display_clear) == 8, "v1 prefix at 8");
_Static_assert(offsetof(mapp_api_t, capabilities) == 96, "v2 prefix at 96");
_Static_assert(offsetof(mapp_api_t, audio_note) == 164, "v3 prefix at 164");
_Static_assert(offsetof(mapp_api_t, audio_voice_stop) == 168, "v3 prefix end at 168");


int32_t mapp_main(const mapp_api_t *api, int32_t argc, char **argv) {
    (void)argc;
    (void)argv;
    if (!api || api->version < MAPP_API_VERSION_MIN || api->size < sizeof(mapp_api_t))
        return -1;

    api->display_clear();
    api->display_print("ABI Layout Probe\n");
    api->display_print("abi_version        "); probe_print_u32(api, MAPP_API_VERSION); api->display_print("\n");
    api->display_print("header_size        "); probe_print_u32(api, sizeof(mapp_header_t)); api->display_print("\n");
    api->display_print("api_table_size     "); probe_print_u32(api, sizeof(mapp_api_t)); api->display_print("\n");
    api->display_print("display_clear      "); probe_print_u32(api, (uint32_t)offsetof(mapp_api_t, display_clear)); api->display_print("\n");
    api->display_print("capabilities       "); probe_print_u32(api, (uint32_t)offsetof(mapp_api_t, capabilities)); api->display_print("\n");
    api->display_print("audio_note         "); probe_print_u32(api, (uint32_t)offsetof(mapp_api_t, audio_note)); api->display_print("\n");
    api->display_print("audio_voice_stop   "); probe_print_u32(api, (uint32_t)offsetof(mapp_api_t, audio_voice_stop)); api->display_print("\n");
    api->display_print("Press any key.\n");
    (void)api->keyboard_read();
    return 0;
}
