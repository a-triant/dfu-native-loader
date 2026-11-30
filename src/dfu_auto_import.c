/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "dfu_auto_import.h"

#include "dfu_diagnostics.h"

#include <string.h>

#define DFU_AUTO_IMPORT_MIN_FRAME UINT64_C(4)
#define DFU_AUTO_IMPORT_MAX_ATTEMPTS 120u

enum dfu_auto_import_status {
    DFU_AUTO_IMPORT_STATUS_NONE = 0,
    DFU_AUTO_IMPORT_STATUS_DISABLED,
    DFU_AUTO_IMPORT_STATUS_READY,
    DFU_AUTO_IMPORT_STATUS_WAITING,
    DFU_AUTO_IMPORT_STATUS_TRIGGERED,
    DFU_AUTO_IMPORT_STATUS_SUCCEEDED,
    DFU_AUTO_IMPORT_STATUS_UNAVAILABLE,
    DFU_AUTO_IMPORT_STATUS_FAILED,
};

static void auto_import_note(dfu_auto_import *state, int status,
                             const char *detail)
{
    if (!state || state->last_status == status)
        return;
    state->last_status = status;
    dfu_diag_emit("auto-import", detail ? detail : "state=unknown");
}

static int auto_import_api_complete(const dfu_auto_import_api *api)
{
    return api && api->domain_get && api->domain_assembly_open &&
           api->assembly_get_image && api->class_from_name &&
           api->class_get_field_from_name && api->field_static_get_value &&
           api->field_get_value && api->class_get_method_from_name &&
           api->runtime_invoke && api->object_get_class && api->class_get_name &&
           api->class_get_namespace;
}

void dfu_auto_import_init(dfu_auto_import *state)
{
    if (!state)
        return;
    memset(state, 0, sizeof(*state));
    state->max_attempts = DFU_AUTO_IMPORT_MAX_ATTEMPTS;
}

nxloader_result dfu_auto_import_configure_api(dfu_auto_import *state,
                                              const dfu_auto_import_api *api,
                                              int enabled)
{
    if (!state)
        return NXLOADER_EINVAL;
    dfu_auto_import_init(state);
    if (!enabled) {
        auto_import_note(state, DFU_AUTO_IMPORT_STATUS_DISABLED,
                         "state=disabled data-mode=direct-or-not-requested");
        return NXLOADER_OK;
    }
    if (!auto_import_api_complete(api)) {
        auto_import_note(state, DFU_AUTO_IMPORT_STATUS_UNAVAILABLE,
                         "state=unavailable required-il2cpp-export-missing");
        return NXLOADER_EUNRESOLVED;
    }
    state->api = *api;
    state->enabled = 1;
    auto_import_note(state, DFU_AUTO_IMPORT_STATUS_READY,
                     "state=ready chain=Assembly-CSharp/DaggerfallUI/FolderBrowserAndroid");
    return NXLOADER_OK;
}

static void *auto_import_find_export(const nxloader_module *module,
                                     const char *name)
{
    uintptr_t address = 0;
    if (!module || !name ||
        nxloader_module_find_export(module, name, &address) != NXLOADER_OK)
        return NULL;
    return (void *)address;
}

nxloader_result dfu_auto_import_configure(dfu_auto_import *state,
                                          const nxloader_module *il2cpp,
                                          int enabled)
{
    dfu_auto_import_api api;

    if (!enabled)
        return dfu_auto_import_configure_api(state, NULL, 0);
    (void)dfu_auto_import_resolve_api(il2cpp, &api);
    return dfu_auto_import_configure_api(state, &api, 1);
}

nxloader_result dfu_auto_import_resolve_api(const nxloader_module *il2cpp,
                                            dfu_auto_import_api *api)
{
    if (!api)
        return NXLOADER_EINVAL;
    memset(api, 0, sizeof(*api));
    api->domain_get = (dfu_auto_import_domain_get_fn)auto_import_find_export(
        il2cpp, "il2cpp_domain_get");
    api->domain_assembly_open =
        (dfu_auto_import_domain_assembly_open_fn)auto_import_find_export(
            il2cpp, "il2cpp_domain_assembly_open");
    api->assembly_get_image =
        (dfu_auto_import_assembly_get_image_fn)auto_import_find_export(
            il2cpp, "il2cpp_assembly_get_image");
    api->class_from_name =
        (dfu_auto_import_class_from_name_fn)auto_import_find_export(
            il2cpp, "il2cpp_class_from_name");
    api->class_get_field_from_name =
        (dfu_auto_import_class_get_field_from_name_fn)auto_import_find_export(
            il2cpp, "il2cpp_class_get_field_from_name");
    api->field_static_get_value =
        (dfu_auto_import_field_static_get_value_fn)auto_import_find_export(
            il2cpp, "il2cpp_field_static_get_value");
    api->field_get_value =
        (dfu_auto_import_field_get_value_fn)auto_import_find_export(
            il2cpp, "il2cpp_field_get_value");
    api->class_get_method_from_name =
        (dfu_auto_import_class_get_method_from_name_fn)auto_import_find_export(
            il2cpp, "il2cpp_class_get_method_from_name");
    api->runtime_invoke =
        (dfu_auto_import_runtime_invoke_fn)auto_import_find_export(
            il2cpp, "il2cpp_runtime_invoke");
    api->object_get_class =
        (dfu_auto_import_object_get_class_fn)auto_import_find_export(
            il2cpp, "il2cpp_object_get_class");
    api->class_get_name =
        (dfu_auto_import_class_get_name_fn)auto_import_find_export(
            il2cpp, "il2cpp_class_get_name");
    api->class_get_namespace =
        (dfu_auto_import_class_get_namespace_fn)auto_import_find_export(
            il2cpp, "il2cpp_class_get_namespace");
    return auto_import_api_complete(api) ? NXLOADER_OK : NXLOADER_EUNRESOLVED;
}

static int auto_import_class_is(dfu_auto_import *state, void *klass,
                                const char *namespace_name, const char *name)
{
    const char *actual_namespace;
    const char *actual_name;
    if (!state || !klass || !namespace_name || !name)
        return 0;
    actual_namespace = state->api.class_get_namespace(klass);
    actual_name = state->api.class_get_name(klass);
    return actual_namespace && actual_name &&
           strcmp(actual_namespace, namespace_name) == 0 &&
           strcmp(actual_name, name) == 0;
}

static int auto_import_wait(dfu_auto_import *state, const char *reason)
{
    auto_import_note(state, DFU_AUTO_IMPORT_STATUS_WAITING, reason);
    return 0;
}

int dfu_auto_import_try_trigger(dfu_auto_import *state, uint64_t frame)
{
    static const char *const assembly_name = "Assembly-CSharp";
    static const char *const dfu_namespace = "DaggerfallWorkshop.Game";
    static const char *const ui_namespace =
        "DaggerfallWorkshop.Game.UserInterface";
    static const char *const wizard_namespace =
        "DaggerfallWorkshop.Game.UserInterfaceWindows";
    dfu_auto_import_api *api;
    void *domain;
    void *assembly;
    const void *image;
    void *dfu_class;
    void *ui_manager_class;
    void *wizard_class;
    void *instance_field;
    void *dfu_instance = NULL;
    void *ui_manager_field;
    void *ui_manager = NULL;
    void *top_method;
    void *top_window;
    void *top_class;
    void *browser_field;
    void *browser = NULL;
    void *browser_class;
    void *pick_method;
    void *exception = NULL;

    if (!state || !state->enabled || state->triggered ||
        frame < DFU_AUTO_IMPORT_MIN_FRAME)
        return 0;
    if (state->attempts >= state->max_attempts) {
        state->enabled = 0;
        auto_import_note(state, DFU_AUTO_IMPORT_STATUS_UNAVAILABLE,
                         "state=unavailable managed-wizard-not-observed");
        return -1;
    }
    state->attempts++;
    api = &state->api;
    domain = api->domain_get();
    if (!domain)
        return auto_import_wait(state, "state=waiting il2cpp-domain");
    assembly = api->domain_assembly_open(domain, assembly_name);
    if (!assembly)
        return auto_import_wait(state, "state=waiting assembly=Assembly-CSharp");
    image = api->assembly_get_image(assembly);
    if (!image)
        return auto_import_wait(state, "state=waiting assembly-image");

    dfu_class = api->class_from_name(image, dfu_namespace, "DaggerfallUI");
    ui_manager_class =
        api->class_from_name(image, ui_namespace, "UserInterfaceManager");
    wizard_class = api->class_from_name(
        image, wizard_namespace, "DaggerfallUnitySetupGameWizard");
    if (!dfu_class || !ui_manager_class || !wizard_class)
        return auto_import_wait(state, "state=waiting Assembly-CSharp classes");

    instance_field = api->class_get_field_from_name(dfu_class, "instance");
    if (!instance_field)
        return auto_import_wait(state, "state=waiting DaggerfallUI.instance");
    api->field_static_get_value(instance_field, &dfu_instance);
    if (!dfu_instance)
        return auto_import_wait(state, "state=waiting DaggerfallUI.instance-value");

    ui_manager_field = api->class_get_field_from_name(dfu_class, "uiManager");
    if (!ui_manager_field)
        return auto_import_wait(state, "state=waiting DaggerfallUI.uiManager");
    api->field_get_value(dfu_instance, ui_manager_field, &ui_manager);
    if (!ui_manager)
        return auto_import_wait(state, "state=waiting UserInterfaceManager-value");

    top_method = api->class_get_method_from_name(ui_manager_class,
                                                  "get_TopWindow", 0);
    if (!top_method)
        return auto_import_wait(state, "state=waiting UserInterfaceManager.get_TopWindow");
    top_window = api->runtime_invoke(top_method, ui_manager, NULL, &exception);
    if (exception) {
        state->enabled = 0;
        auto_import_note(state, DFU_AUTO_IMPORT_STATUS_FAILED,
                         "state=failed get_TopWindow-exception");
        return -1;
    }
    if (!top_window)
        return auto_import_wait(state, "state=waiting setup-wizard-window");

    top_class = api->object_get_class(top_window);
    if (!auto_import_class_is(state, top_class, wizard_namespace,
                              "DaggerfallUnitySetupGameWizard"))
        return auto_import_wait(state, "state=waiting setup-wizard-top-window");

    browser_field = api->class_get_field_from_name(wizard_class, "browser");
    if (!browser_field)
        browser_field = api->class_get_field_from_name(top_class, "browser");
    if (!browser_field)
        return auto_import_wait(state, "state=waiting setup-wizard.browser");
    api->field_get_value(top_window, browser_field, &browser);
    if (!browser)
        return auto_import_wait(state, "state=waiting FolderBrowserAndroid-value");
    browser_class = api->object_get_class(browser);
    if (!auto_import_class_is(state, browser_class, ui_namespace,
                              "FolderBrowserAndroid"))
        return auto_import_wait(state, "state=waiting FolderBrowserAndroid-instance");

    pick_method = api->class_get_method_from_name(browser_class,
                                                   "PickArena2Folder", 0);
    if (!pick_method)
        return auto_import_wait(state, "state=waiting FolderBrowserAndroid.PickArena2Folder");
    exception = NULL;
    (void)api->runtime_invoke(pick_method, browser, NULL, &exception);
    if (exception) {
        state->enabled = 0;
        auto_import_note(state, DFU_AUTO_IMPORT_STATUS_FAILED,
                         "state=failed FolderBrowserAndroid.PickArena2Folder-exception");
        return -1;
    }
    state->triggered = 1;
    state->enabled = 0;
    auto_import_note(state, DFU_AUTO_IMPORT_STATUS_TRIGGERED,
                     "state=triggered original=FolderBrowserAndroid.PickArena2Folder");
    return 1;
}

int dfu_auto_import_import_succeeded(dfu_auto_import *state)
{
    static const char *const assembly_name = "Assembly-CSharp";
    void *domain;
    void *assembly;
    const void *image;
    void *unity_class;
    void *instance_field;
    void *unity_instance = NULL;
    void *validated_field;
    unsigned char validated = 0;

    if (!state || !state->triggered || !auto_import_api_complete(&state->api))
        return 0;
    if (state->import_succeeded)
        return 1;

    domain = state->api.domain_get();
    if (!domain)
        return 0;
    assembly = state->api.domain_assembly_open(domain, assembly_name);
    if (!assembly)
        return 0;
    image = state->api.assembly_get_image(assembly);
    if (!image)
        return 0;
    unity_class = state->api.class_from_name(image, "DaggerfallWorkshop",
                                             "DaggerfallUnity");
    if (!unity_class)
        return 0;
    instance_field = state->api.class_get_field_from_name(unity_class,
                                                          "instance");
    validated_field = state->api.class_get_field_from_name(
        unity_class, "isPathValidated");
    if (!instance_field || !validated_field)
        return 0;
    state->api.field_static_get_value(instance_field, &unity_instance);
    if (!unity_instance)
        return 0;
    state->api.field_get_value(unity_instance, validated_field, &validated);
    if (!validated)
        return 0;

    state->import_succeeded = 1;
    auto_import_note(state, DFU_AUTO_IMPORT_STATUS_SUCCEEDED,
                     "state=managed-import-success isPathValidated=1");
    return 1;
}
