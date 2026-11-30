/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "dfu_sdl_identity.h"

#include <stdio.h>
#include <string.h>

static int exact_name_matches(const char *name)
{
    return name && strstr(name, DFU_SDL_AUTOMATED_NAME) != NULL;
}

const char *dfu_sdl_identity_match_reason(
    const dfu_sdl_device_identity *identity)
{
    if (!identity)
        return "invalid-identity";
    if (exact_name_matches(identity->name))
        return "name";
    if (identity->vendor_known && identity->product_known &&
        identity->vendor == DFU_SDL_AUTOMATED_VENDOR &&
        identity->product == DFU_SDL_AUTOMATED_PRODUCT)
        return "vendor-product";
    return "none";
}

int dfu_sdl_identity_matches(const dfu_sdl_device_identity *identity)
{
    return strcmp(dfu_sdl_identity_match_reason(identity), "none") != 0;
}

int dfu_sdl_path_matches(const char *expected, const char *observed)
{
    return expected && *expected && observed && *observed &&
           strcmp(expected, observed) == 0;
}

int dfu_sdl_guid_to_hex(const dfu_sdl_guid *guid, char *output,
                        size_t output_size)
{
    if (!guid || !output || output_size < sizeof(guid->data) * 2u + 1u)
        return -1;
    for (size_t index = 0; index < sizeof(guid->data); ++index)
        (void)snprintf(output + index * 2u, output_size - index * 2u,
                       "%02x", guid->data[index]);
    output[sizeof(guid->data) * 2u] = '\0';
    return 0;
}

int dfu_sdl_format_inventory(const dfu_sdl_inventory_entry *entry,
                             char *output, size_t output_size)
{
    int written;

    if (!entry || !output || output_size == 0)
        return -1;
    written = snprintf(
        output, output_size,
        "sdl-candidate index=%d name=%s guid=%s vendor=0x%04x "
        "product=0x%04x version=0x%04x type=%d instance=%d "
        "gamecontroller=%d controller-name=%s mapping=%s path=%s",
        entry->index, entry->name ? entry->name : "unavailable",
        entry->guid ? entry->guid : "unavailable", entry->vendor,
        entry->product, entry->product_version, entry->type,
        entry->instance_id, entry->is_game_controller,
        entry->controller_name ? entry->controller_name : "unavailable",
        entry->mapping ? entry->mapping : "unavailable",
        entry->path ? entry->path : "unavailable");
    return written >= 0 && (size_t)written < output_size ? written : -1;
}
