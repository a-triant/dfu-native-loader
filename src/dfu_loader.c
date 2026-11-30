/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "dfu_loader.h"

#include <elf.h>
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define DFU_MAX_GUEST_FILE (512u * 1024u * 1024u)
#define DFU_MAX_GUEST_IMAGE (1024u * 1024u * 1024u)
#define DFU_TRAMPOLINE_POOL (64u * 1024u)

static int exception_probe_requested(void)
{
    const char *value = getenv("DFU_EXCEPTION_PROBE");
    return value && strcmp(value, "1") == 0;
}

static int is_libil2cpp_path(const char *path)
{
    const char *basename;
    if (!path)
        return 0;
    basename = strrchr(path, '/');
    basename = basename ? basename + 1 : path;
    return strcmp(basename, "libil2cpp.so") == 0;
}

static int is_burst_path(const char *path)
{
    const char *basename;
    if (!path)
        return 0;
    basename = strrchr(path, '/');
    basename = basename ? basename + 1 : path;
    return strcmp(basename, "lib_burst_generated.so") == 0;
}

static void dfu_loader_log(void *userdata, nxloader_log_level level,
                           const char *message)
{
    (void)userdata;
    if (level <= NXLOADER_LOG_WARNING)
        fprintf(stderr, "[dfu/nxloader] %s\n", message ? message : "(none)");
}

static int read_file_bytes(int fd, off_t offset, void *destination,
                           size_t size)
{
    unsigned char *bytes = destination;
    while (size != 0) {
        ssize_t count = pread(fd, bytes, size, offset);
        if (count < 0 && errno == EINTR)
            continue;
        if (count <= 0)
            return 0;
        bytes += (size_t)count;
        offset += count;
        size -= (size_t)count;
    }
    return 1;
}

static size_t align4_size(size_t value)
{
    return (value + 3u) & ~(size_t)3u;
}

static int hex_digit(unsigned char value)
{
    if (value >= '0' && value <= '9')
        return value - '0';
    if (value >= 'a' && value <= 'f')
        return value - 'a' + 10;
    if (value >= 'A' && value <= 'F')
        return value - 'A' + 10;
    return -1;
}

static int build_id_matches(const unsigned char *build_id, size_t size,
                            const char *expected_hex)
{
    size_t expected_size;
    if (!build_id || !expected_hex)
        return 0;
    expected_size = strlen(expected_hex);
    if (expected_size != size * 2u)
        return 0;
    for (size_t index = 0; index < size; ++index) {
        int high = hex_digit((unsigned char)expected_hex[index * 2u]);
        int low = hex_digit((unsigned char)expected_hex[index * 2u + 1u]);
        if (high < 0 || low < 0 || build_id[index] !=
                                      (unsigned char)((high << 4) | low))
            return 0;
    }
    return 1;
}

int dfu_file_build_id_matches(const char *path, const char *expected_hex)
{
    int fd = -1;
    struct stat stat_value;
    Elf64_Ehdr header;
    Elf64_Phdr *program_headers = NULL;
    int matched = 0;

    if (!path || !expected_hex || !*expected_hex)
        return 0;
    fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0 || fstat(fd, &stat_value) != 0 ||
        !read_file_bytes(fd, 0, &header, sizeof(header)) ||
        memcmp(header.e_ident, ELFMAG, SELFMAG) != 0 ||
        header.e_ident[EI_CLASS] != ELFCLASS64 ||
        header.e_ident[EI_DATA] != ELFDATA2LSB ||
        header.e_phentsize != sizeof(Elf64_Phdr) || header.e_phnum == 0 ||
        header.e_phnum > 4096u ||
        header.e_phoff > (Elf64_Off)stat_value.st_size ||
        (Elf64_Xword)header.e_phnum * sizeof(Elf64_Phdr) >
            (Elf64_Xword)stat_value.st_size - header.e_phoff)
        goto done;

    program_headers = calloc(header.e_phnum, sizeof(*program_headers));
    if (!program_headers ||
        !read_file_bytes(fd, (off_t)header.e_phoff, program_headers,
                         (size_t)header.e_phnum * sizeof(*program_headers)))
        goto done;

    for (size_t index = 0; index < header.e_phnum && !matched; ++index) {
        const Elf64_Phdr *program = &program_headers[index];
        unsigned char *notes;
        size_t cursor = 0;
        if (program->p_type != PT_NOTE || program->p_filesz == 0 ||
            program->p_filesz > SIZE_MAX ||
            program->p_offset > (Elf64_Off)stat_value.st_size ||
            program->p_filesz > (Elf64_Xword)stat_value.st_size -
                                     program->p_offset ||
            program->p_filesz > 1024u * 1024u)
            continue;
        notes = malloc((size_t)program->p_filesz);
        if (!notes || !read_file_bytes(fd, (off_t)program->p_offset, notes,
                                       (size_t)program->p_filesz)) {
            free(notes);
            continue;
        }
        while (cursor + sizeof(Elf64_Nhdr) <= (size_t)program->p_filesz) {
            Elf64_Nhdr note;
            size_t name_offset;
            size_t descriptor_offset;
            size_t next;
            memcpy(&note, notes + cursor, sizeof(note));
            name_offset = cursor + sizeof(note);
            descriptor_offset = name_offset + align4_size(note.n_namesz);
            next = descriptor_offset + align4_size(note.n_descsz);
            if (name_offset > (size_t)program->p_filesz ||
                descriptor_offset > (size_t)program->p_filesz ||
                next > (size_t)program->p_filesz)
                break;
            if (note.n_type == NT_GNU_BUILD_ID && note.n_namesz >= 3u &&
                memcmp(notes + name_offset, "GNU", 3u) == 0 &&
                build_id_matches(notes + descriptor_offset, note.n_descsz,
                                 expected_hex))
                matched = 1;
            cursor = next;
        }
        free(notes);
    }

done:
    free(program_headers);
    if (fd >= 0)
        close(fd);
    return matched;
}

nxloader_result dfu_open_module(const char *path, int allow_foreign_arch,
                                nxloader_module **out)
{
    nxloader_config config;
    nxloader_result result;

    if (!path || !out)
        return NXLOADER_EINVAL;
    *out = NULL;
    nxloader_config_init(&config);
    config.expected_arch = NXLOADER_ARCH_AARCH64;
    /* This binary is a host-side parser. A device build removes the foreign
     * flag; it is never a mechanism for executing ARM code on x86. */
    config.flags |= NXLOADER_CONFIG_FILE_BACKED_TEXT;
    /* The exact managed-exception diagnostic probe may need an auxiliary
     * branch pool near the large libil2cpp image.  Keep this opt-in and
     * filename-scoped; ordinary inspection and runtime loads retain the
     * default hook reachability contract. */
    if (exception_probe_requested() && is_libil2cpp_path(path))
        config.flags |= NXLOADER_CONFIG_FAR_HOOKS;
    if (allow_foreign_arch)
        config.flags |= NXLOADER_CONFIG_ALLOW_FOREIGN_ARCH;
    /* This is not a general relaxation. The optional Burst helper is the only
     * inspected DFU ELF with a RELRO span crossing unmapped PT_LOAD padding;
     * its late/conditional status is recorded in the report. */
    if (is_burst_path(path))
        config.flags |= NXLOADER_CONFIG_ALLOW_RELRO_GAPS;
    config.max_file_size = DFU_MAX_GUEST_FILE;
    config.max_image_size = DFU_MAX_GUEST_IMAGE;
    config.trampoline_pool_size = DFU_TRAMPOLINE_POOL;
    config.log = dfu_loader_log;
    result = nxloader_module_create(&config, out);
    if (result != NXLOADER_OK)
        return result;
    result = nxloader_module_load_file(*out, path);
    if (result != NXLOADER_OK) {
        nxloader_module_destroy(*out);
        *out = NULL;
    }
    return result;
}

static nxloader_result dfu_open(const char *path, nxloader_module **out)
{
    return dfu_open_module(path, 1, out);
}

static void dfu_fill_probe(nxloader_module *module, dfu_module_probe *out)
{
    nxloader_module_info info;
    uintptr_t address = 0;

    memset(out, 0, sizeof(*out));
    memset(&info, 0, sizeof(info));
    info.struct_size = sizeof(info);
    if (nxloader_module_get_info(module, &info) != NXLOADER_OK)
        return;
    out->arch = info.arch;
    out->state = info.state;
    out->image_size = info.image_size;
    out->mapping_size = info.mapping_size;
    out->segment_count = info.segment_count;
    out->symbol_count = info.symbol_count;
    out->relocation_count = info.relocation_count;
    out->needed_count = info.needed_count;
    if (nxloader_module_soname(module))
        snprintf(out->soname, sizeof(out->soname), "%s",
                 nxloader_module_soname(module));
    if (nxloader_module_find_export(module, "JNI_OnLoad", &address) ==
        NXLOADER_OK) {
        out->jni_export_count = 1;
        /* The address is inside the probe image, which is unmapped before this
         * function returns. Keep the count, never hand out a stale pointer. */
        out->jni_onload_address = 0;
    }
}

nxloader_result dfu_probe_file(const char *path, dfu_module_probe *out)
{
    nxloader_module *module = NULL;
    nxloader_result result;

    if (!out)
        return NXLOADER_EINVAL;
    result = dfu_open(path, &module);
    if (result != NXLOADER_OK)
        return result;
    dfu_fill_probe(module, out);
    nxloader_module_destroy(module);
    return NXLOADER_OK;
}

nxloader_result dfu_probe_local_relocations(const char *path,
                                             dfu_module_probe *out)
{
    nxloader_module *module = NULL;
    nxloader_result result;

    if (!out)
        return NXLOADER_EINVAL;
    result = dfu_open(path, &module);
    if (result != NXLOADER_OK)
        return result;
    result = nxloader_module_relocate(module);
    dfu_fill_probe(module, out);
    nxloader_module_destroy(module);
    return result;
}

const char *dfu_loader_contract(void)
{
    return "load -> local-relocate -> resolve-all-imports -> finalize-W^X "
           "-> init-arrays -> JNI_OnLoad; no implicit phase transitions";
}
