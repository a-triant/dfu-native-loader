/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Exercise the real runtime factory before any family/payload is prepared.
 * No Android instructions, graphics, files, saves or caches are touched. */
#include "dfu_runtime.h"
#include <assert.h>
#include <stdio.h>

int main(int argc, char **argv)
{
    dfu_runtime_config config;
    dfu_runtime *runtime = NULL;
    dfu_runtime_receipt receipt = {.struct_size=sizeof(receipt)};
    nxloader_result result;
    assert(argc == 2);
    dfu_runtime_config_init(&config);
    config.payload_dir = argv[1];
    config.stop_after = DFU_RUNTIME_STOP_FINALIZE;
    config.graphics = 0;
    result = dfu_runtime_create(&config, &runtime);
    if (result != NXLOADER_OK) {
        assert(result == NXLOADER_EINVAL && !runtime);
        puts("runtime-create=invalid-mode guest-executed=0");
        return 2;
    }
    assert(runtime);
    dfu_runtime_get_receipt(runtime, &receipt);
    assert(!receipt.mapped && !receipt.finalized &&
           !receipt.main_initializers && !receipt.native_render_called &&
           !receipt.guest_swap_calls && !receipt.host_swap_calls);
    dfu_runtime_destroy(runtime);
    puts("runtime-create=PASS guest-executed=0");
    return 0;
}
