/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Narrow Android/Bionic-to-host adapters used by the DFU guest.  The guest
 * objects are not passed directly to glibc when their layouts differ.
 */
#ifndef DFU_BIONIC_H
#define DFU_BIONIC_H

#include <stddef.h>
#include <stdint.h>

/* Returns a provider address for an explicitly bridged Bionic symbol, or
 * NULL when the name belongs to another adapter/direct host lookup. */
void *dfu_bionic_lookup(const char *name);

/* Configure the extracted Unity Data root used by the narrow Android/APK
 * path bridge. The value is copied and may be cleared with NULL. */
void dfu_bionic_set_data_root(const char *root);

/* Configure the persistent APK-asset root used by Unity's native
 * jar:file/Addressables path bridge.  This is intentionally separate from
 * the extracted Unity Data root above: DFU keeps bin/Data in the loader-owned
 * payload while ordinary APK assets live below files/DaggerfallUnity/assets.
 */
void dfu_bionic_set_asset_root(const char *root);

/* The audit found these as weak undefined optional imports. They
 * deliberately have no provider: nxloader's weak relocation path must write
 * the ELF addend (zero for this guest), not a fake non-zero function. */
int dfu_bionic_is_weak_zero_symbol(const char *name);

/* Returns a non-zero address for an ABI-compatible host data object such as
 * environ or _ctype_, or NULL when the name is not handled here. */
void *dfu_bionic_data_lookup(const char *name);

/* Enable the exact, build-guarded Unity Swappy wait compatibility path.  The
 * runtime calls this only after it has verified the owner libunity build and
 * its Swappy selector bytes. */
void dfu_bionic_enable_swappy_wait_fallback(void);

/* Enable the same narrowly classified wait fallback for a separately proven
 * build-family caller and condition/state relationship. */
int dfu_bionic_enable_swappy_wait_fallback_for(
    uintptr_t caller_vma, uintptr_t state_before_condition);

#if defined(DFU_BIONIC_SEMAPHORE_TEST_HOOKS)
/* Compiled only into the focused host test, never the runtime. */
typedef void (*dfu_bionic_semaphore_test_hook)(
    const char *stage, const void *guest, void *argument);
void dfu_bionic_test_set_semaphore_hook(dfu_bionic_semaphore_test_hook hook,
                                        void *argument);
void dfu_bionic_test_with_bridge_lock(void (*action)(void *), void *argument);
#endif

#endif /* DFU_BIONIC_H */
