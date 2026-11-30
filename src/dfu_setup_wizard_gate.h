/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef DFU_SETUP_WIZARD_GATE_H
#define DFU_SETUP_WIZARD_GATE_H

#include "nxloader.h"
#include "dfu_setup_gate_diagnostics.h"

typedef void *(*dfu_setup_domain_get_fn)(void);
typedef void *(*dfu_setup_domain_assembly_open_fn)(void *, const char *);
typedef const void *(*dfu_setup_assembly_get_image_fn)(void *);
typedef void *(*dfu_setup_class_from_name_fn)(const void *, const char *,
                                               const char *);
typedef void *(*dfu_setup_class_get_field_fn)(void *, const char *);
typedef void *(*dfu_setup_class_get_method_fn)(void *, const char *, int);
typedef void (*dfu_setup_field_static_get_fn)(void *, void *);
typedef void (*dfu_setup_field_get_fn)(void *, void *, void *);
typedef void *(*dfu_setup_runtime_invoke_fn)(void *, void *, void **,
                                              void **);
typedef void *(*dfu_setup_object_get_class_fn)(void *);
typedef void *(*dfu_setup_object_unbox_fn)(void *);
typedef const char *(*dfu_setup_class_get_string_fn)(void *);

typedef struct dfu_setup_wizard_api {
    dfu_setup_domain_get_fn domain_get;
    dfu_setup_domain_assembly_open_fn domain_assembly_open;
    dfu_setup_assembly_get_image_fn assembly_get_image;
    dfu_setup_class_from_name_fn class_from_name;
    dfu_setup_class_get_field_fn class_get_field_from_name;
    dfu_setup_class_get_method_fn class_get_method_from_name;
    dfu_setup_field_static_get_fn field_static_get_value;
    dfu_setup_field_get_fn field_get_value;
    dfu_setup_runtime_invoke_fn runtime_invoke;
    dfu_setup_object_get_class_fn object_get_class;
    dfu_setup_object_unbox_fn object_unbox;
    dfu_setup_class_get_string_fn class_get_name;
    dfu_setup_class_get_string_fn class_get_namespace;
} dfu_setup_wizard_api;

typedef struct dfu_setup_wizard_gate {
    dfu_setup_wizard_api api;
    const void *image;
    void *wizard_class;
    void *dfu_instance_field;
    void *dfu_ui_manager_field;
    void *ui_manager_class;
    void *top_window_method;
    void *current_stage_field;
    void *optimization_manager_class;
    void *optimization_manager_owns_interface_method;
    int require_optimization_manager_inactive;
    int optimization_manager_owns_interface;
    int configured;
    int resolved;
    int api_ready;
    dfu_setup_gate_resolve_state resolve_state;
} dfu_setup_wizard_gate;

void dfu_setup_wizard_gate_init(dfu_setup_wizard_gate *gate);
nxloader_result dfu_setup_wizard_gate_configure(
    dfu_setup_wizard_gate *gate, const nxloader_module *il2cpp,
    int require_optimization_manager_inactive);
nxloader_result dfu_setup_wizard_gate_configure_api(
    dfu_setup_wizard_gate *gate, const dfu_setup_wizard_api *api,
    int require_optimization_manager_inactive);
void dfu_setup_wizard_gate_set_api_ready(dfu_setup_wizard_gate *gate,
                                         int ready);

/* Reads the live managed TopWindow and currentStage.  Any missing metadata,
 * null owner, or managed exception fails closed. */
int dfu_setup_wizard_gate_options_active(dfu_setup_wizard_gate *gate);

#endif /* DFU_SETUP_WIZARD_GATE_H */
