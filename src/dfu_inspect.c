/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "dfu_loader.h"

#include <stdio.h>
#include <stdlib.h>

static void print_probe(const char *path, const dfu_module_probe *probe,
                        nxloader_result relocation)
{
    printf("path=%s soname=%s arch=%s state=%s image=%zu mapping=%zu "
           "segments=%zu symbols=%zu relocs=%zu needed=%zu JNI_OnLoad=%s",
           path, probe->soname, nxloader_arch_string(probe->arch),
           nxloader_state_string(probe->state), probe->image_size,
           probe->mapping_size, probe->segment_count, probe->symbol_count,
           probe->relocation_count, probe->needed_count,
           probe->jni_export_count ? "yes" : "no");
    if (relocation != NXLOADER_EINVAL)
        printf(" local_relocate=%s", nxloader_result_string(relocation));
    putchar('\n');
}

int main(int argc, char **argv)
{
    int failures = 0;

    if (argc < 2) {
        fprintf(stderr, "usage: %s ELF...\n", argv[0]);
        return 2;
    }
    printf("contract=%s\n", dfu_loader_contract());
    for (int index = 1; index < argc; ++index) {
        dfu_module_probe probe;
        nxloader_result result = dfu_probe_file(argv[index], &probe);
        if (result != NXLOADER_OK) {
            fprintf(stderr, "%s: %s\n", argv[index],
                    nxloader_result_string(result));
            failures++;
            continue;
        }
        nxloader_result relocation =
            dfu_probe_local_relocations(argv[index], &probe);
        print_probe(argv[index], &probe, relocation);
        if (relocation != NXLOADER_OK)
            failures++;
    }
    return failures ? 1 : 0;
}
