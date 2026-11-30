/* SPDX-License-Identifier: GPL-3.0-or-later */

#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif

#include <dlfcn.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

static const char *const library_candidates[] = {
    "libgbm.so.1",
    "libGLESv3.so",
    "libGLESv3.so.1",
    "libGLESv2.so.2",
    "libGLESv2.so",
    "libEGL.so.1",
    "libEGL.so",
    NULL,
};

static const char *const symbol_candidates[] = {
    "gbm_surface_create",
    "glGetString",
    "eglGetDisplay",
    NULL,
};

static const char *path_basename(const char *path)
{
    const char *slash;
    if (!path)
        return "";
    slash = strrchr(path, '/');
    return slash ? slash + 1 : path;
}

static int canonical_provider_name(const char *name)
{
    static const char *const names[] = {
        "libgbm.so", "libgbm.so.1", "libEGL.so", "libEGL.so.1",
        "libEGL.so.0", "libGLESv2.so", "libGLESv2.so.2",
        "libGLESv2.so.0", "libGLESv3.so", "libGLESv3.so.1", NULL,
    };
    static const char *const versioned_prefixes[] = {
        "libgbm.so.", "libEGL.so.", "libGLESv2.so.", "libGLESv3.so.",
        "libEGL_mesa.so.", "libGLES_mesa.so.", "libGLdispatch.so.",
        "libGLX_mesa.so.",
        NULL,
    };
    size_t index;
    if (!name)
        return 1;
    for (index = 0; names[index]; ++index) {
        if (strcmp(name, names[index]) == 0)
            return 1;
    }
    for (index = 0; versioned_prefixes[index]; ++index) {
        if (strncmp(name, versioned_prefixes[index],
                    strlen(versioned_prefixes[index])) == 0)
            return 1;
    }
    return 0;
}

static int observe_provider(const char *library, char *output,
                            size_t output_size)
{
    void *handle;
    size_t symbol_index;
    int saw_symbol = 0;
    int saw_canonical = 0;

    handle = dlopen(library, RTLD_NOW | RTLD_LOCAL);
    if (!handle) {
        fprintf(stderr, "provider-candidate=%s load=FAIL\n", library);
        return 0;
    }

    for (symbol_index = 0; symbol_candidates[symbol_index]; ++symbol_index) {
        void *address = dlsym(handle, symbol_candidates[symbol_index]);
        Dl_info info;
        char resolved[PATH_MAX];
        const char *path = NULL;
        struct stat file_info;

        if (!address)
            continue;
        saw_symbol = 1;
        memset(&info, 0, sizeof(info));
        if (dladdr(address, &info) != 0 && info.dli_fname)
            path = info.dli_fname;
        if (path && realpath(path, resolved))
            path = resolved;
        if (!path || path[0] != '/') {
            fprintf(stderr,
                    "provider-candidate=%s symbol=%s load=PASS provider=unknown selection=skip\n",
                    library, symbol_candidates[symbol_index]);
            continue;
        }
        if (canonical_provider_name(path_basename(path))) {
            saw_canonical = 1;
            fprintf(stderr,
                    "provider-candidate=%s symbol=%s load=PASS provider=%s selection=canonical-wrapper\n",
                    library, symbol_candidates[symbol_index], path);
            continue;
        }
        if (stat(path, &file_info) != 0 || !S_ISREG(file_info.st_mode) ||
            strlen(path) + 1U > output_size) {
            fprintf(stderr,
                    "provider-candidate=%s symbol=%s load=PASS provider=%s selection=invalid\n",
                    library, symbol_candidates[symbol_index], path);
            continue;
        }
        memcpy(output, path, strlen(path) + 1U);
        fprintf(stderr,
                "provider-candidate=%s symbol=%s load=PASS provider=%s selection=selected\n",
                library, symbol_candidates[symbol_index], path);
        (void)dlclose(handle);
        return 1;
    }
    if (!saw_symbol) {
        fprintf(stderr,
                "provider-candidate=%s load=PASS symbols=none selection=skip\n",
                library);
    } else if (saw_canonical) {
        fprintf(stderr,
                "provider-candidate=%s load=PASS selection=canonical-only\n",
                library);
    } else {
        fprintf(stderr,
                "provider-candidate=%s load=PASS selection=skip\n",
                library);
    }
    (void)dlclose(handle);
    return 0;
}

int main(void)
{
    char provider[PATH_MAX];
    size_t library_index;

    for (library_index = 0; library_candidates[library_index]; ++library_index) {
        if (observe_provider(library_candidates[library_index], provider,
                             sizeof(provider))) {
            puts(provider);
            return 0;
        }
    }
    fputs("provider-probe=unavailable\n", stderr);
    return 1;
}
