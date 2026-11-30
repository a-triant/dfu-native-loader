/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef DFU_SDL_IDENTITY_H
#define DFU_SDL_IDENTITY_H

#include <stddef.h>
#include <stdint.h>

#define DFU_SDL_AUTOMATED_NAME "DFU Phase4C Automated Gamepad"
#define DFU_SDL_AUTOMATED_VENDOR UINT16_C(0x045e)
#define DFU_SDL_AUTOMATED_PRODUCT UINT16_C(0x028e)

typedef struct dfu_sdl_guid {
    uint8_t data[16];
} dfu_sdl_guid;

typedef struct dfu_sdl_device_identity {
    const char *name;
    int vendor_known;
    int product_known;
    uint16_t vendor;
    uint16_t product;
} dfu_sdl_device_identity;

typedef struct dfu_sdl_inventory_entry {
    int index;
    const char *name;
    const char *guid;
    const char *path;
    uint16_t vendor;
    uint16_t product;
    uint16_t product_version;
    int type;
    int instance_id;
    int is_game_controller;
    const char *controller_name;
    const char *mapping;
} dfu_sdl_inventory_entry;

/* Returns a stable reason for the automated selection predicate. */
const char *dfu_sdl_identity_match_reason(
    const dfu_sdl_device_identity *identity);
int dfu_sdl_identity_matches(const dfu_sdl_device_identity *identity);
int dfu_sdl_path_matches(const char *expected, const char *observed);

int dfu_sdl_guid_to_hex(const dfu_sdl_guid *guid, char *output,
                        size_t output_size);
int dfu_sdl_format_inventory(const dfu_sdl_inventory_entry *entry,
                             char *output, size_t output_size);

#endif /* DFU_SDL_IDENTITY_H */
