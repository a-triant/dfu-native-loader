/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef DFU_AUTO_IMPORT_H
#define DFU_AUTO_IMPORT_H

#include <stdint.h>

#include "nxloader.h"

/* These are the public IL2CPP exports used by the exact v1.1.1.9 managed
 * picker path.  Keeping them behind an explicit table makes the call chain
 * auditable and lets the host test exercise the state machine without
 * executing the Android guest. */
typedef void *(*dfu_auto_import_domain_get_fn)(void);
typedef void *(*dfu_auto_import_domain_assembly_open_fn)(
    void *domain, const char *name);
typedef const void *(*dfu_auto_import_assembly_get_image_fn)(void *assembly);
typedef void *(*dfu_auto_import_class_from_name_fn)(
    const void *image, const char *namespace_name, const char *name);
typedef void *(*dfu_auto_import_class_get_field_from_name_fn)(
    void *klass, const char *name);
typedef void (*dfu_auto_import_field_static_get_value_fn)(
    void *field, void *value);
typedef void (*dfu_auto_import_field_get_value_fn)(
    void *object, void *field, void *value);
typedef void *(*dfu_auto_import_class_get_method_from_name_fn)(
    void *klass, const char *name, int parameter_count);
typedef void *(*dfu_auto_import_runtime_invoke_fn)(
    void *method, void *object, void **parameters, void **exception);
typedef void *(*dfu_auto_import_object_get_class_fn)(void *object);
typedef const char *(*dfu_auto_import_class_get_name_fn)(void *klass);
typedef const char *(*dfu_auto_import_class_get_namespace_fn)(void *klass);

typedef struct dfu_auto_import_api {
    dfu_auto_import_domain_get_fn domain_get;
    dfu_auto_import_domain_assembly_open_fn domain_assembly_open;
    dfu_auto_import_assembly_get_image_fn assembly_get_image;
    dfu_auto_import_class_from_name_fn class_from_name;
    dfu_auto_import_class_get_field_from_name_fn class_get_field_from_name;
    dfu_auto_import_field_static_get_value_fn field_static_get_value;
    dfu_auto_import_field_get_value_fn field_get_value;
    dfu_auto_import_class_get_method_from_name_fn class_get_method_from_name;
    dfu_auto_import_runtime_invoke_fn runtime_invoke;
    dfu_auto_import_object_get_class_fn object_get_class;
    dfu_auto_import_class_get_name_fn class_get_name;
    dfu_auto_import_class_get_namespace_fn class_get_namespace;
} dfu_auto_import_api;

typedef struct dfu_auto_import {
    dfu_auto_import_api api;
    unsigned attempts;
    unsigned max_attempts;
    int enabled;
    int triggered;
    int import_succeeded;
    int last_status;
} dfu_auto_import;

void dfu_auto_import_init(dfu_auto_import *state);

/* Resolve the exact IL2CPP export contract from the mapped guest libil2cpp.
 * This is intentionally non-fatal: an unavailable optional inbox trigger
 * must not change the proven no-input Import UI startup path. */
nxloader_result dfu_auto_import_configure(dfu_auto_import *state,
                                          const nxloader_module *il2cpp,
                                          int enabled);

/* Resolve the IL2CPP export table from the mapped module without enabling the
 * inbox auto-import.  Other native-to-managed entry points (the in-game
 * Optimization Manager) need the same table and must not depend on
 * DFU_AUTO_IMPORT, which is 0 in an ordinary session. */
nxloader_result dfu_auto_import_resolve_api(const nxloader_module *il2cpp,
                                            dfu_auto_import_api *api);

/* Testable form of configure(), using the same resolved export table. */
nxloader_result dfu_auto_import_configure_api(dfu_auto_import *state,
                                              const dfu_auto_import_api *api,
                                              int enabled);

/* Called on Unity's existing nativeRender/main thread.  It retries only while
 * the authentic setup wizard and its Android folder browser have not yet
 * appeared.  A successful invocation marks the request complete so the
 * original NativeFilePicker callback path runs exactly once. */
int dfu_auto_import_try_trigger(dfu_auto_import *state, uint64_t frame);

/* After the original picker/import coroutine raises its confirmation event,
 * DaggerfallUnity's private isPathValidated field becomes true.  This is the
 * managed success receipt used by the ZIP-source cleanup caller; filesystem
 * shape alone is deliberately insufficient. */
int dfu_auto_import_import_succeeded(dfu_auto_import *state);

#endif /* DFU_AUTO_IMPORT_H */
