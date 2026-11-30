/*
 * probe_util.h — tiny division-free helpers for the ABI probe apps.
 *
 * The SDK target is freestanding with no libc, and this Homebrew ARM
 * toolchain cannot link libgcc's __aeabi_uidiv for Cortex-M0+, so these
 * helpers use only shifts and subtraction. Values printed here are small
 * (versions, offsets, sizes, board ids).
 */

#pragma once

#include "mapp.h"

/* Decimal digits of `value`, most significant first. Up to 10 digits, which
   covers every uint32_t. Repeated subtraction avoids division, which this
   freestanding toolchain cannot link for Cortex-M0+. */
static inline void probe_print_u32(const mapp_api_t *api, uint32_t value) {
    char text[11];
    uint32_t pos = sizeof text;
    text[--pos] = '\0';
    do {
        uint32_t digit = 0;
        while (value >= 10u) {
            value -= 10u;
            digit++;
        }
        text[--pos] = (char)('0' + digit);
        if (value < 10u) break; /* consumed the leading digit */
    } while (value != 0);

    api->display_print(&text[pos]);
}
