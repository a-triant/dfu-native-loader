/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "dfu_setup_wizard_gate.h"

#include <stdio.h>
#include <stdint.h>
#include <string.h>

static void *setup_find_export(const nxloader_module *module,
                               const char *name)
{
    uintptr_t address = 0;

    if (!module || !name ||
        nxloader_module_find_export(module, name, &address) != NXLOADER_OK)
        return NULL;
    return (void *)address;
}

void dfu_setup_wizard_gate_init(dfu_setup_wizard_gate *gate)
{
    if (gate)
        memset(gate, 0, sizeof(*gate));
}

nxloader_result dfu_setup_wizard_gate_configure_api(
    dfu_setup_wizard_gate *gate, const dfu_setup_wizard_api *api,
    int require_optimization_manager_inactive)
{
    if (!gate || !api)
        return NXLOADER_EINVAL;
    dfu_setup_wizard_gate_init(gate);
    if (!api->domain_get || !api->domain_assembly_open ||
        !api->assembly_get_image || !api->class_from_name ||
        !api->class_get_field_from_name || !api->class_get_method_from_name ||
        !api->field_static_get_value || !api->field_get_value ||
        !api->runtime_invoke || !api->object_get_class)
        return NXLOADER_EUNRESOLVED;
    if (require_optimization_manager_inactive && !api->object_unbox)
        return NXLOADER_EUNRESOLVED;
    gate->api = *api;
    gate->require_optimization_manager_inactive =
        require_optimization_manager_inactive != 0;
    gate->configured = 1;
    gate->api_ready = 1;
    return NXLOADER_OK;
}

void dfu_setup_wizard_gate_set_api_ready(dfu_setup_wizard_gate *gate,
                                         int ready)
{
    if (gate)
        gate->api_ready = ready != 0;
}

nxloader_result dfu_setup_wizard_gate_configure(
    dfu_setup_wizard_gate *gate, const nxloader_module *il2cpp,
    int require_optimization_manager_inactive)
{
    dfu_setup_wizard_api api;

    if (!gate)
        return NXLOADER_EINVAL;
    memset(&api, 0, sizeof(api));
    api.domain_get = (dfu_setup_domain_get_fn)setup_find_export(
        il2cpp, "il2cpp_domain_get");
    api.domain_assembly_open = (dfu_setup_domain_assembly_open_fn)
        setup_find_export(il2cpp, "il2cpp_domain_assembly_open");
    api.assembly_get_image = (dfu_setup_assembly_get_image_fn)
        setup_find_export(il2cpp, "il2cpp_assembly_get_image");
    api.class_from_name = (dfu_setup_class_from_name_fn)setup_find_export(
        il2cpp, "il2cpp_class_from_name");
    api.class_get_field_from_name = (dfu_setup_class_get_field_fn)
        setup_find_export(il2cpp, "il2cpp_class_get_field_from_name");
    api.class_get_method_from_name = (dfu_setup_class_get_method_fn)
        setup_find_export(il2cpp, "il2cpp_class_get_method_from_name");
    api.field_static_get_value = (dfu_setup_field_static_get_fn)
        setup_find_export(il2cpp, "il2cpp_field_static_get_value");
    api.field_get_value = (dfu_setup_field_get_fn)setup_find_export(
        il2cpp, "il2cpp_field_get_value");
    api.runtime_invoke = (dfu_setup_runtime_invoke_fn)setup_find_export(
        il2cpp, "il2cpp_runtime_invoke");
    api.object_get_class = (dfu_setup_object_get_class_fn)
        setup_find_export(il2cpp, "il2cpp_object_get_class");
    api.object_unbox = (dfu_setup_object_unbox_fn)setup_find_export(
        il2cpp, "il2cpp_object_unbox");
#if defined(DFU_SETUP_GATE_DIAGNOSTICS)
    /* These metadata-name exports are diagnostic-only and optional. */
    api.class_get_name = (dfu_setup_class_get_string_fn)setup_find_export(
        il2cpp, "il2cpp_class_get_name");
    api.class_get_namespace = (dfu_setup_class_get_string_fn)
        setup_find_export(il2cpp, "il2cpp_class_get_namespace");
#endif
    return dfu_setup_wizard_gate_configure_api(
        gate, &api, require_optimization_manager_inactive);
}

static int setup_resolve(dfu_setup_wizard_gate *gate)
{
    static const char assembly_name[] = "Assembly-CSharp";
    static const char game_namespace[] = "DaggerfallWorkshop.Game";
    static const char ui_namespace[] = "DaggerfallWorkshop.Game.UserInterface";
    static const char window_namespace[] =
        "DaggerfallWorkshop.Game.UserInterfaceWindows";
    static const char optimization_namespace[] =
        "DaggerfallWorkshop.PortableRuntimeV2";
    void *domain;
    void *assembly;
    void *dfu_class;

    if (!gate || !gate->configured)
        return 0;
    if (gate->resolved)
        return 1;
    gate->resolve_state = DFU_SETUP_GATE_RESOLVE_DOMAIN_UNAVAILABLE;
    domain = gate->api.domain_get();
    if (!domain)
        return 0;
    gate->resolve_state = DFU_SETUP_GATE_RESOLVE_ASSEMBLY_UNAVAILABLE;
    assembly = gate->api.domain_assembly_open(domain, assembly_name);
    if (!assembly)
        return 0;
    gate->resolve_state = DFU_SETUP_GATE_RESOLVE_IMAGE_UNAVAILABLE;
    gate->image = gate->api.assembly_get_image(assembly);
    if (!gate->image)
        return 0;
    gate->resolve_state = DFU_SETUP_GATE_RESOLVE_WIZARD_CLASS_UNAVAILABLE;
    gate->wizard_class = gate->api.class_from_name(
        gate->image, window_namespace, "DaggerfallUnitySetupGameWizard");
    gate->resolve_state = DFU_SETUP_GATE_RESOLVE_UI_MANAGER_CLASS_UNAVAILABLE;
    gate->ui_manager_class = gate->api.class_from_name(
        gate->image, ui_namespace, "UserInterfaceManager");
    gate->resolve_state = DFU_SETUP_GATE_RESOLVE_DFU_CLASS_UNAVAILABLE;
    dfu_class = gate->api.class_from_name(
        gate->image, game_namespace, "DaggerfallUI");
    if (dfu_class) {
        gate->resolve_state = DFU_SETUP_GATE_RESOLVE_DFU_FIELDS_UNAVAILABLE;
        gate->dfu_instance_field = gate->api.class_get_field_from_name(
            dfu_class, "instance");
        gate->dfu_ui_manager_field = gate->api.class_get_field_from_name(
            dfu_class, "uiManager");
    }
    if (!gate->wizard_class) {
        gate->resolve_state = DFU_SETUP_GATE_RESOLVE_WIZARD_CLASS_UNAVAILABLE;
        return 0;
    }
    if (!gate->ui_manager_class) {
        gate->resolve_state = DFU_SETUP_GATE_RESOLVE_UI_MANAGER_CLASS_UNAVAILABLE;
        return 0;
    }
    if (!dfu_class) {
        gate->resolve_state = DFU_SETUP_GATE_RESOLVE_DFU_CLASS_UNAVAILABLE;
        return 0;
    }
    if (!gate->dfu_instance_field || !gate->dfu_ui_manager_field) {
        gate->resolve_state = DFU_SETUP_GATE_RESOLVE_DFU_FIELDS_UNAVAILABLE;
        return 0;
    }
    gate->resolve_state = DFU_SETUP_GATE_RESOLVE_TOP_WINDOW_METHOD_UNAVAILABLE;
    gate->top_window_method = gate->api.class_get_method_from_name(
        gate->ui_manager_class, "get_TopWindow", 0);
    gate->current_stage_field = gate->api.class_get_field_from_name(
        gate->wizard_class, "currentStage");
    if (!gate->top_window_method) {
        gate->resolve_state =
            DFU_SETUP_GATE_RESOLVE_TOP_WINDOW_METHOD_UNAVAILABLE;
        return 0;
    }
    if (!gate->current_stage_field) {
        gate->resolve_state = DFU_SETUP_GATE_RESOLVE_STAGE_FIELD_UNAVAILABLE;
        return 0;
    }
    if (gate->require_optimization_manager_inactive) {
        gate->resolve_state =
            DFU_SETUP_GATE_RESOLVE_OPTIMIZATION_CLASS_UNAVAILABLE;
        gate->optimization_manager_class = gate->api.class_from_name(
            gate->image, optimization_namespace,
            "PortableRuntimeV2OptimizationManager");
        if (!gate->optimization_manager_class)
            return 0;
        gate->resolve_state =
            DFU_SETUP_GATE_RESOLVE_OPTIMIZATION_GETTER_UNAVAILABLE;
        gate->optimization_manager_owns_interface_method =
            gate->api.class_get_method_from_name(
                gate->optimization_manager_class,
                "get_OwnsStartupInterface", 0);
        if (!gate->optimization_manager_owns_interface_method)
            return 0;
    }
    gate->resolve_state = DFU_SETUP_GATE_RESOLVE_READY;
    gate->resolved = 1;
    return 1;
}

static int setup_optimization_manager_owns_interface(
    dfu_setup_wizard_gate *gate, int *owns_interface,
    dfu_setup_gate_manager_result *manager_result,
    uintptr_t *managed_exception)
{
    void *boxed = NULL;
    void *unboxed;
    void *exception = NULL;
    uint8_t value;

    if (managed_exception)
        *managed_exception = 0u;
    if (manager_result)
        *manager_result = DFU_SETUP_GATE_MANAGER_METHOD_UNAVAILABLE;
    if (!gate || !owns_interface ||
        !gate->optimization_manager_owns_interface_method ||
        !gate->api.object_unbox)
        return 0;
    boxed = gate->api.runtime_invoke(
        gate->optimization_manager_owns_interface_method, NULL, NULL,
        &exception);
    if (exception) {
        if (manager_result)
            *manager_result = DFU_SETUP_GATE_MANAGER_INVOKE_EXCEPTION;
        if (managed_exception)
            *managed_exception = (uintptr_t)exception;
        return 0;
    }
    if (!boxed) {
        if (manager_result)
            *manager_result = DFU_SETUP_GATE_MANAGER_NULL_RESULT;
        return 0;
    }
    unboxed = gate->api.object_unbox(boxed);
    if (!unboxed) {
        if (manager_result)
            *manager_result = DFU_SETUP_GATE_MANAGER_NULL_UNBOX;
        return 0;
    }
    memcpy(&value, unboxed, sizeof(value));
    *owns_interface = value != 0;
    gate->optimization_manager_owns_interface = *owns_interface;
    if (manager_result)
        *manager_result = value ? DFU_SETUP_GATE_MANAGER_TRUE
                                : DFU_SETUP_GATE_MANAGER_FALSE;
    return 1;
}

static int setup_gate_finish(dfu_setup_wizard_gate *gate,
                             dfu_setup_gate_snapshot *snapshot, int active,
                             dfu_setup_gate_reason reason)
{
    if (gate) {
        snapshot->configured = gate->configured;
        snapshot->api_ready = gate->api_ready;
        snapshot->resolved = gate->resolved;
        snapshot->resolve_state = gate->resolve_state;
        snapshot->manager_required =
            gate->require_optimization_manager_inactive;
        snapshot->manager_method_resolved =
            gate->optimization_manager_owns_interface_method != NULL;
        snapshot->optimization_getter =
            (uintptr_t)gate->optimization_manager_owns_interface_method;
        snapshot->wizard_class = (uintptr_t)gate->wizard_class;
    }
    snapshot->gate_result = active != 0;
    snapshot->reason = reason;
    dfu_setup_gate_diag_gate(snapshot);
    return active != 0;
}

int dfu_setup_wizard_gate_options_active(dfu_setup_wizard_gate *gate)
{
    dfu_setup_gate_snapshot snapshot;
    void *dfu_instance = NULL;
    void *ui_manager = NULL;
    void *top_window;
    void *top_class;
    void *exception = NULL;
    int32_t current_stage = -1;
    int manager_owns_interface = 0;
    int active = 0;
    dfu_setup_gate_manager_result manager_result =
        DFU_SETUP_GATE_MANAGER_NOT_INVOKED;
    dfu_setup_gate_reason reason = DFU_SETUP_GATE_REASON_NONE;

    memset(&snapshot, 0, sizeof(snapshot));
    snapshot.current_stage = -1;
    snapshot.manager_result = DFU_SETUP_GATE_MANAGER_NOT_INVOKED;
    if (!gate) {
        reason = DFU_SETUP_GATE_REASON_UNCONFIGURED;
        return setup_gate_finish(NULL, &snapshot, 0, reason);
    }
    snapshot.configured = gate->configured;
    gate->optimization_manager_owns_interface = 0;
    snapshot.api_ready = gate->api_ready;
    snapshot.resolved = gate->resolved;
    snapshot.resolve_state = gate->resolve_state;
    snapshot.manager_required = gate->require_optimization_manager_inactive;
    snapshot.manager_method_resolved =
        gate->optimization_manager_owns_interface_method != NULL;
    snapshot.optimization_getter =
        (uintptr_t)gate->optimization_manager_owns_interface_method;
    snapshot.wizard_class = (uintptr_t)gate->wizard_class;
    snapshot.manager_result = gate->require_optimization_manager_inactive
        ? DFU_SETUP_GATE_MANAGER_NOT_INVOKED
        : DFU_SETUP_GATE_MANAGER_NOT_REQUIRED;

    if (!gate->configured) {
        reason = DFU_SETUP_GATE_REASON_UNCONFIGURED;
        goto done;
    }
    if (!gate->api_ready) {
        reason = DFU_SETUP_GATE_REASON_RENDER_NOT_READY;
        goto done;
    }
    if (!setup_resolve(gate)) {
        reason = DFU_SETUP_GATE_REASON_RESOLUTION_UNAVAILABLE;
        goto done;
    }
    snapshot.resolved = gate->resolved;
    snapshot.resolve_state = gate->resolve_state;
    snapshot.manager_method_resolved =
        gate->optimization_manager_owns_interface_method != NULL;
    snapshot.optimization_getter =
        (uintptr_t)gate->optimization_manager_owns_interface_method;
    snapshot.wizard_class = (uintptr_t)gate->wizard_class;
    if (gate->require_optimization_manager_inactive &&
        (!setup_optimization_manager_owns_interface(
             gate, &manager_owns_interface, &manager_result,
             &snapshot.managed_exception) || manager_owns_interface)) {
        snapshot.manager_result = manager_result;
        reason = manager_owns_interface
            ? DFU_SETUP_GATE_REASON_MANAGER_OWNS_INTERFACE
            : DFU_SETUP_GATE_REASON_MANAGER_UNAVAILABLE;
        goto done;
    }
    if (gate->require_optimization_manager_inactive)
        snapshot.manager_result = manager_result;
    gate->api.field_static_get_value(gate->dfu_instance_field,
                                     &dfu_instance);
    snapshot.dfu_instance = (uintptr_t)dfu_instance;
    if (!dfu_instance) {
        reason = DFU_SETUP_GATE_REASON_DFU_INSTANCE_UNAVAILABLE;
        goto done;
    }
    gate->api.field_get_value(dfu_instance, gate->dfu_ui_manager_field,
                              &ui_manager);
    snapshot.ui_manager = (uintptr_t)ui_manager;
    if (!ui_manager) {
        reason = DFU_SETUP_GATE_REASON_UI_MANAGER_UNAVAILABLE;
        goto done;
    }
    top_window = gate->api.runtime_invoke(gate->top_window_method,
                                           ui_manager, NULL, &exception);
    snapshot.managed_exception = (uintptr_t)exception;
    snapshot.top_window = (uintptr_t)top_window;
    if (exception) {
        reason = DFU_SETUP_GATE_REASON_TOP_WINDOW_EXCEPTION;
        goto done;
    }
    if (!top_window) {
        reason = DFU_SETUP_GATE_REASON_TOP_WINDOW_UNAVAILABLE;
        goto done;
    }
    top_class = gate->api.object_get_class(top_window);
    snapshot.top_class = (uintptr_t)top_class;
    if (!top_class) {
        reason = DFU_SETUP_GATE_REASON_TOP_CLASS_UNAVAILABLE;
        goto done;
    }
    snapshot.top_class_matches_wizard = top_class == gate->wizard_class;
#if defined(DFU_SETUP_GATE_DIAGNOSTICS)
    if (gate->api.class_get_namespace) {
        const char *name_space = gate->api.class_get_namespace(top_class);
        if (name_space)
            (void)snprintf(snapshot.top_class_namespace,
                           sizeof(snapshot.top_class_namespace), "%s",
                           name_space);
    } else {
        (void)snprintf(snapshot.top_class_namespace,
                       sizeof(snapshot.top_class_namespace), "unavailable");
    }
    if (gate->api.class_get_name) {
        const char *name = gate->api.class_get_name(top_class);
        if (name)
            (void)snprintf(snapshot.top_class_name,
                           sizeof(snapshot.top_class_name), "%s", name);
    } else {
        (void)snprintf(snapshot.top_class_name,
                       sizeof(snapshot.top_class_name), "unavailable");
    }
#endif
    if (!snapshot.top_class_matches_wizard) {
        reason = DFU_SETUP_GATE_REASON_TOP_CLASS_MISMATCH;
        goto done;
    }
    gate->api.field_get_value(top_window, gate->current_stage_field,
                              &current_stage);
    snapshot.current_stage = current_stage;
    active = current_stage == 3;
    reason = active ? DFU_SETUP_GATE_REASON_STAGE_MATCH
                    : DFU_SETUP_GATE_REASON_STAGE_MISMATCH;

done:
    return setup_gate_finish(gate, &snapshot, active, reason);
}
