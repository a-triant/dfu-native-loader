/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "dfu_render_target_diag.h"

#include "dfu_loader.h"
#include "dfu_perf_render_graph.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define DFU_RENDER_TARGET_DIAG_BUILD_ID \
    "b3cd255b3bea72b0602920394313fbcdc7929df7"

typedef void *(*diag_domain_get_fn)(void);
typedef void *(*diag_domain_assembly_open_fn)(void *domain,
                                               const char *name);
typedef const void *(*diag_assembly_get_image_fn)(void *assembly);
typedef void *(*diag_class_from_name_fn)(const void *image,
                                         const char *namespace_name,
                                         const char *name);
typedef void *(*diag_class_get_method_from_name_fn)(void *klass,
                                                     const char *name,
                                                     int parameter_count);
typedef void *(*diag_class_get_field_from_name_fn)(void *klass,
                                                    const char *name);
typedef void (*diag_field_get_value_fn)(void *object, void *field,
                                        void *value);
typedef void (*diag_field_set_value_object_fn)(void *object, void *field,
                                               void *value);
typedef void *(*diag_runtime_invoke_fn)(void *method, void *object,
                                        void **parameters, void **exception);
typedef void *(*diag_object_unbox_fn)(void *object);
typedef void *(*diag_object_new_fn)(void *klass);

typedef struct diag_managed_api {
    diag_domain_get_fn domain_get;
    diag_domain_assembly_open_fn domain_assembly_open;
    diag_assembly_get_image_fn assembly_get_image;
    diag_class_from_name_fn class_from_name;
    diag_class_get_method_from_name_fn class_get_method_from_name;
    diag_class_get_field_from_name_fn class_get_field_from_name;
    diag_field_get_value_fn field_get_value;
    diag_field_set_value_object_fn field_set_value_object;
    diag_runtime_invoke_fn runtime_invoke;
    diag_object_unbox_fn object_unbox;
    diag_object_new_fn object_new;
} diag_managed_api;

typedef struct diag_impl {
    diag_managed_api api;
    const void *image;
    const void *core_image;

    void *game_manager_class;
    void *dfu_unity_class;
    void *settings_class;
    void *ascreen_class;
    void *retro_presentation_class;
    void *camera_class;
    void *screen_class;
    void *component_class;
    void *game_object_class;
    void *render_texture_class;
    void *texture_class;

    void *game_manager_instance_method;
    void *game_manager_main_camera_method;
    void *game_manager_retro_presenter_method;
    void *game_manager_is_playing_method;
    void *settings_getter;
    void *settings_retro_mode_getter;
    void *settings_retro_mode_setter;
    void *retro_source_field;
    void *camera_target_getter;
    void *camera_target_setter;
    void *camera_pixel_width_getter;
    void *camera_pixel_height_getter;
    void *screen_width_getter;
    void *screen_height_getter;
    void *screen_current_resolution_getter;
    void *ascreen_width_getter;
    void *ascreen_height_getter;
    void *component_game_object_getter;
    void *game_object_active_self_getter;
    void *game_object_set_active_method;
    void *render_texture_constructor;
    void *render_texture_create_method;
    void *render_texture_filter_mode_setter;
    void *render_texture_width_getter;
    void *render_texture_height_getter;

    void *manager;
    void *settings;
    void *camera;
    void *presenter;
    void *presenter_game_object;
    void *render_texture;
    void *original_camera_target;
    void *original_source;
    int original_presenter_active;
    int original_retro_mode;
    int physical_width;
    int physical_height;

    unsigned resolve_attempts;
    unsigned successful_render_count;
    uint64_t setup_frame;
    uint64_t last_render_frame;
    int contract_ready;
    int setup_complete;
    int restored;
    int disabled;
    int mode_forced;
    int last_forced_mode;
    int camera_touched;
    int source_touched;
    int active_touched;
    int identity_reported;
    int unavailable_reported;
    int receipt_reported;
    int restore_reported;
    int restore_failure_reported;
} diag_impl;

static void *diag_find_export(const nxloader_module *module, const char *name)
{
    uintptr_t address = 0;

    if (!module || !name ||
        nxloader_module_find_export(module, name, &address) != NXLOADER_OK)
        return NULL;
    return (void *)(uintptr_t)address;
}

static int diag_api_complete(const diag_managed_api *api)
{
    return api && api->domain_get && api->domain_assembly_open &&
           api->assembly_get_image && api->class_from_name &&
           api->class_get_method_from_name && api->class_get_field_from_name &&
           api->field_get_value && api->field_set_value_object &&
           api->runtime_invoke && api->object_unbox && api->object_new;
}

static void diag_report_unavailable(diag_impl *impl, const char *reason)
{
    if (!impl || impl->unavailable_reported)
        return;
    impl->unavailable_reported = 1;
    (void)fprintf(stderr,
                  "PHASE52_RENDER_TARGET_DIAG status=UNAVAILABLE reason=%s "
                  "persistent_settings=unchanged\n",
                  reason ? reason : "managed-contract");
}

static void *diag_invoke(diag_impl *impl, void *method, void *object,
                         void **parameters, int *ok)
{
    void *exception = NULL;
    void *result;

    if (ok)
        *ok = 0;
    if (!impl || !method || !impl->api.runtime_invoke)
        return NULL;
    result = impl->api.runtime_invoke(method, object, parameters, &exception);
    if (exception)
        return NULL;
    if (ok)
        *ok = 1;
    return result;
}

static void *diag_invoke_zero(diag_impl *impl, void *method, void *object,
                              int *ok)
{
    return diag_invoke(impl, method, object, NULL, ok);
}

static int diag_invoke_one_void(diag_impl *impl, void *method, void *object,
                                void *argument)
{
    void *parameters[1];
    int ok = 0;

    parameters[0] = argument;
    (void)diag_invoke(impl, method, object, parameters, &ok);
    return ok;
}

static int diag_read_int(diag_impl *impl, void *method, void *object,
                         int *value)
{
    void *boxed;
    void *unboxed;
    int ok = 0;

    if (!value)
        return 0;
    boxed = diag_invoke_zero(impl, method, object, &ok);
    unboxed = ok && boxed ? impl->api.object_unbox(boxed) : NULL;
    if (!unboxed)
        return 0;
    memcpy(value, unboxed, sizeof(*value));
    return 1;
}

static int diag_read_bool(diag_impl *impl, void *method, void *object,
                          int *value)
{
    void *boxed;
    void *unboxed;
    unsigned char raw = 0;
    int ok = 0;

    if (!value)
        return 0;
    boxed = diag_invoke_zero(impl, method, object, &ok);
    unboxed = ok && boxed ? impl->api.object_unbox(boxed) : NULL;
    if (!unboxed)
        return 0;
    memcpy(&raw, unboxed, sizeof(raw));
    *value = raw != 0;
    return 1;
}

static int diag_read_resolution(diag_impl *impl, void *method, void *object,
                                int *width, int *height)
{
    void *boxed;
    void *unboxed;
    int values[2];
    int ok = 0;

    if (!width || !height)
        return 0;
    boxed = diag_invoke_zero(impl, method, object, &ok);
    unboxed = ok && boxed ? impl->api.object_unbox(boxed) : NULL;
    if (!unboxed)
        return 0;
    memcpy(values, unboxed, sizeof(values));
    *width = values[0];
    *height = values[1];
    return 1;
}

static void diag_snapshot_init(dfu_render_target_diag_snapshot *snapshot)
{
    if (!snapshot)
        return;
    memset(snapshot, 0, sizeof(*snapshot));
    snapshot->settings_retro_mode = -1;
    snapshot->forced_retro_mode = -1;
    snapshot->screen_width = -1;
    snapshot->screen_height = -1;
    snapshot->current_resolution_width = -1;
    snapshot->current_resolution_height = -1;
    snapshot->ascreen_width = -1;
    snapshot->ascreen_height = -1;
    snapshot->camera_pixel_width = -1;
    snapshot->camera_pixel_height = -1;
    snapshot->target_texture_present = -1;
    snapshot->target_texture_width = -1;
    snapshot->target_texture_height = -1;
    snapshot->target_identity_match = -1;
}

static int diag_read_snapshot(diag_impl *impl,
                              dfu_render_target_diag_snapshot *snapshot)
{
    void *target;
    int value;
    int ok = 1;

    if (!impl || !snapshot || !impl->setup_complete)
        return 0;
    diag_snapshot_init(snapshot);
    snapshot->forced_retro_mode = impl->last_forced_mode;
    if (!diag_read_int(impl, impl->settings_retro_mode_getter,
                       impl->settings, &snapshot->settings_retro_mode))
        ok = 0;
    /* Screen/currentResolution are evidence fields, not activation gates.
     * The owner injected getter may be unavailable on this build; preserve
     * UNKNOWN in the bounded receipt while still qualifying the real camera
     * target below. */
    (void)diag_read_int(impl, impl->screen_width_getter, NULL,
                        &snapshot->screen_width);
    (void)diag_read_int(impl, impl->screen_height_getter, NULL,
                        &snapshot->screen_height);
    (void)diag_read_resolution(impl, impl->screen_current_resolution_getter,
                               NULL, &snapshot->current_resolution_width,
                               &snapshot->current_resolution_height);
    if (impl->ascreen_width_getter &&
        !diag_read_int(impl, impl->ascreen_width_getter, NULL,
                       &snapshot->ascreen_width))
        snapshot->ascreen_width = -1;
    if (impl->ascreen_height_getter &&
        !diag_read_int(impl, impl->ascreen_height_getter, NULL,
                       &snapshot->ascreen_height))
        snapshot->ascreen_height = -1;
    if (!diag_read_int(impl, impl->camera_pixel_width_getter, impl->camera,
                       &snapshot->camera_pixel_width))
        ok = 0;
    if (!diag_read_int(impl, impl->camera_pixel_height_getter, impl->camera,
                       &snapshot->camera_pixel_height))
        ok = 0;
    target = diag_invoke_zero(impl, impl->camera_target_getter, impl->camera,
                              &value);
    if (!value)
        ok = 0;
    else {
        snapshot->target_texture_present = target != NULL;
        snapshot->target_identity_match = target == impl->render_texture;
        if (target) {
            if (!diag_read_int(impl, impl->render_texture_width_getter, target,
                               &snapshot->target_texture_width))
                ok = 0;
            if (!diag_read_int(impl, impl->render_texture_height_getter, target,
                               &snapshot->target_texture_height))
                ok = 0;
        }
    }
    return ok;
}

int dfu_render_target_diag_snapshot_qualified(
    const dfu_render_target_diag_snapshot *snapshot)
{
    if (!snapshot)
        return 0;
    return snapshot->target_texture_present == 1 &&
           snapshot->target_identity_match == 1 &&
           snapshot->target_texture_width == DFU_RENDER_TARGET_DIAG_WIDTH &&
           snapshot->target_texture_height == DFU_RENDER_TARGET_DIAG_HEIGHT &&
           snapshot->camera_pixel_width == DFU_RENDER_TARGET_DIAG_WIDTH &&
           snapshot->camera_pixel_height == DFU_RENDER_TARGET_DIAG_HEIGHT;
}

static void *diag_class_method(diag_impl *impl, void *klass,
                               const char *name, int parameters)
{
    if (!impl || !klass || !name)
        return NULL;
    return impl->api.class_get_method_from_name(klass, name, parameters);
}

static int diag_resolve_contract(diag_impl *impl)
{
    void *domain;
    void *assembly;
    void *core_assembly;
    void *manager_class;
    void *dfu_unity_class;
    void *settings_class;
    void *ascreen_class;
    void *retro_class;
    void *camera_class;
    void *screen_class;
    void *component_class;
    void *game_object_class;
    void *render_texture_class;
    void *texture_class;
    void *field;
    void *width_method;
    void *height_method;

    if (!impl || impl->disabled || impl->contract_ready)
        return impl && impl->contract_ready;
    if (impl->resolve_attempts >=
        DFU_RENDER_TARGET_DIAG_MAX_RESOLVE_ATTEMPTS) {
        diag_report_unavailable(impl, "managed-contract-timeout");
        return 0;
    }
    ++impl->resolve_attempts;
    domain = impl->api.domain_get();
    if (!domain)
        return 0;
    assembly = impl->api.domain_assembly_open(domain, "Assembly-CSharp");
    core_assembly = impl->api.domain_assembly_open(domain,
                                                   "UnityEngine.CoreModule");
    if (!assembly || !core_assembly)
        return 0;
    impl->image = impl->api.assembly_get_image(assembly);
    impl->core_image = impl->api.assembly_get_image(core_assembly);
    if (!impl->image || !impl->core_image)
        return 0;

    manager_class = impl->api.class_from_name(
        impl->image, "DaggerfallWorkshop.Game", "GameManager");
    dfu_unity_class = impl->api.class_from_name(
        impl->image, "DaggerfallWorkshop", "DaggerfallUnity");
    settings_class = impl->api.class_from_name(
        impl->image, "DaggerfallWorkshop", "SettingsManager");
    ascreen_class = impl->api.class_from_name(
        impl->image, "DaggerfallWorkshop.Game", "AScreen");
    retro_class = impl->api.class_from_name(
        impl->image, "DaggerfallWorkshop.Utility", "RetroPresentation");
    camera_class = impl->api.class_from_name(impl->core_image, "UnityEngine",
                                             "Camera");
    screen_class = impl->api.class_from_name(impl->core_image, "UnityEngine",
                                             "Screen");
    component_class = impl->api.class_from_name(
        impl->core_image, "UnityEngine", "Component");
    game_object_class = impl->api.class_from_name(
        impl->core_image, "UnityEngine", "GameObject");
    render_texture_class = impl->api.class_from_name(
        impl->core_image, "UnityEngine", "RenderTexture");
    texture_class = impl->api.class_from_name(impl->core_image, "UnityEngine",
                                              "Texture");
    if (!manager_class || !dfu_unity_class || !settings_class || !retro_class ||
        !camera_class || !screen_class || !component_class ||
        !game_object_class || !render_texture_class)
        return 0;

    impl->game_manager_instance_method =
        diag_class_method(impl, manager_class, "get_Instance", 0);
    impl->game_manager_main_camera_method =
        diag_class_method(impl, manager_class, "get_MainCamera", 0);
    impl->game_manager_retro_presenter_method =
        diag_class_method(impl, manager_class, "get_RetroPresenter", 0);
    impl->game_manager_is_playing_method =
        diag_class_method(impl, manager_class, "IsPlayingGame", 0);
    impl->settings_getter =
        diag_class_method(impl, dfu_unity_class, "get_Settings", 0);
    impl->settings_retro_mode_getter =
        diag_class_method(impl, settings_class, "get_RetroRenderingMode", 0);
    impl->settings_retro_mode_setter =
        diag_class_method(impl, settings_class, "set_RetroRenderingMode", 1);
    field = impl->api.class_get_field_from_name(retro_class,
                                                 "RetroPresentationSource");
    impl->retro_source_field = field;

    impl->camera_target_getter =
        diag_class_method(impl, camera_class, "get_targetTexture", 0);
    impl->camera_target_setter =
        diag_class_method(impl, camera_class, "set_targetTexture", 1);
    impl->camera_pixel_width_getter =
        diag_class_method(impl, camera_class, "get_pixelWidth", 0);
    impl->camera_pixel_height_getter =
        diag_class_method(impl, camera_class, "get_pixelHeight", 0);
    impl->screen_width_getter =
        diag_class_method(impl, screen_class, "get_width", 0);
    impl->screen_height_getter =
        diag_class_method(impl, screen_class, "get_height", 0);
    impl->screen_current_resolution_getter =
        diag_class_method(impl, screen_class, "get_currentResolution", 0);
    impl->component_game_object_getter =
        diag_class_method(impl, component_class, "get_gameObject", 0);
    impl->game_object_active_self_getter =
        diag_class_method(impl, game_object_class, "get_activeSelf", 0);
    impl->game_object_set_active_method =
        diag_class_method(impl, game_object_class, "SetActive", 1);
    impl->render_texture_constructor =
        diag_class_method(impl, render_texture_class, ".ctor", 3);
    impl->render_texture_create_method =
        diag_class_method(impl, render_texture_class, "Create", 0);
    impl->render_texture_filter_mode_setter =
        diag_class_method(impl, render_texture_class, "set_filterMode", 1);
    width_method = diag_class_method(impl, render_texture_class, "get_width", 0);
    height_method =
        diag_class_method(impl, render_texture_class, "get_height", 0);
    if ((!width_method || !height_method) && texture_class) {
        width_method = width_method
                          ? width_method
                          : diag_class_method(impl, texture_class, "get_width",
                                              0);
        height_method = height_method
                            ? height_method
                            : diag_class_method(impl, texture_class,
                                                "get_height", 0);
    }
    impl->render_texture_width_getter = width_method;
    impl->render_texture_height_getter = height_method;

    if (ascreen_class) {
        impl->ascreen_width_getter =
            diag_class_method(impl, ascreen_class, "get_width", 0);
        impl->ascreen_height_getter =
            diag_class_method(impl, ascreen_class, "get_height", 0);
    }

    if (!impl->game_manager_instance_method ||
        !impl->game_manager_main_camera_method ||
        !impl->game_manager_retro_presenter_method ||
        !impl->game_manager_is_playing_method || !impl->settings_getter ||
        !impl->settings_retro_mode_getter ||
        !impl->settings_retro_mode_setter || !impl->retro_source_field ||
        !impl->camera_target_getter || !impl->camera_target_setter ||
        !impl->camera_pixel_width_getter || !impl->camera_pixel_height_getter ||
        !impl->screen_width_getter || !impl->screen_height_getter ||
        !impl->screen_current_resolution_getter ||
        !impl->component_game_object_getter ||
        !impl->game_object_active_self_getter ||
        !impl->game_object_set_active_method ||
        !impl->render_texture_constructor || !impl->render_texture_create_method ||
        !impl->render_texture_width_getter ||
        !impl->render_texture_height_getter)
        return 0;
    impl->game_manager_class = manager_class;
    impl->dfu_unity_class = dfu_unity_class;
    impl->settings_class = settings_class;
    impl->ascreen_class = ascreen_class;
    impl->retro_presentation_class = retro_class;
    impl->camera_class = camera_class;
    impl->screen_class = screen_class;
    impl->component_class = component_class;
    impl->game_object_class = game_object_class;
    impl->render_texture_class = render_texture_class;
    impl->texture_class = texture_class;
    impl->contract_ready = 1;
    (void)fprintf(stderr,
                  "PHASE52_RENDER_TARGET_DIAG managed_contract=PASS "
                  "owner=GameManager.MainCamera+RetroPresentation "
                  "assemblies=Assembly-CSharp,UnityEngine.CoreModule\n");
    return 1;
}

static int diag_restore_partial(diag_impl *impl)
{
    int mode = impl ? impl->original_retro_mode : 0;
    int restore_ok = 1;

    if (!impl)
        return 0;
    if (impl->mode_forced && impl->settings_retro_mode_setter &&
        impl->settings) {
        if (diag_invoke_one_void(impl, impl->settings_retro_mode_setter,
                                 impl->settings, &mode))
            impl->mode_forced = 0;
        else
            restore_ok = 0;
    }
    if (impl->source_touched && impl->retro_source_field && impl->presenter)
        impl->api.field_set_value_object(impl->presenter,
                                         impl->retro_source_field,
                                         impl->original_source);
    if (impl->camera_touched && impl->camera_target_setter && impl->camera)
        if (!diag_invoke_one_void(impl, impl->camera_target_setter,
                                  impl->camera,
                                  impl->original_camera_target))
            restore_ok = 0;
    if (impl->active_touched && impl->game_object_set_active_method &&
        impl->presenter_game_object) {
        int active = impl->original_presenter_active;
        if (!diag_invoke_one_void(impl, impl->game_object_set_active_method,
                                  impl->presenter_game_object, &active))
            restore_ok = 0;
    }
    return restore_ok;
}

static int diag_setup(diag_impl *impl, uint64_t frame)
{
    void *manager;
    void *camera;
    void *presenter;
    void *settings;
    void *game_object;
    void *target;
    int playing;
    int mode;
    int active;
    int ok;
    int width = DFU_RENDER_TARGET_DIAG_WIDTH;
    int height = DFU_RENDER_TARGET_DIAG_HEIGHT;
    int depth = 24;
    void *parameters[3];
    void *render_texture;
    void *created;
    unsigned char created_value = 1;

    if (!impl || impl->disabled || !diag_resolve_contract(impl))
        return 0;
    manager = diag_invoke_zero(impl, impl->game_manager_instance_method, NULL,
                               &ok);
    if (!ok || !manager)
        return 0;
    if (!diag_read_bool(impl, impl->game_manager_is_playing_method, manager,
                        &playing))
        return 0;
    if (!playing)
        return 0;
    camera = diag_invoke_zero(impl, impl->game_manager_main_camera_method,
                              manager, &ok);
    if (!ok || !camera)
        return 0;
    presenter = diag_invoke_zero(
        impl, impl->game_manager_retro_presenter_method, manager, &ok);
    if (!ok || !presenter)
        return 0;
    settings = diag_invoke_zero(impl, impl->settings_getter, NULL, &ok);
    if (!ok || !settings ||
        !diag_read_int(impl, impl->settings_retro_mode_getter, settings,
                       &mode))
        return 0;
    if (mode != 0) {
        diag_report_unavailable(impl, "owner-retro-mode-already-active");
        impl->disabled = 1;
        return 0;
    }
    game_object = diag_invoke_zero(impl, impl->component_game_object_getter,
                                   presenter, &ok);
    if (!ok || !game_object ||
        !diag_read_bool(impl, impl->game_object_active_self_getter, game_object,
                        &active))
        return 0;
    target = diag_invoke_zero(impl, impl->camera_target_getter, camera, &ok);
    if (!ok)
        return 0;
    impl->manager = manager;
    impl->settings = settings;
    impl->camera = camera;
    impl->presenter = presenter;
    impl->presenter_game_object = game_object;
    impl->original_camera_target = target;
    impl->original_presenter_active = active;
    impl->original_retro_mode = mode;
    impl->original_source = NULL;
    impl->api.field_get_value(presenter, impl->retro_source_field,
                              &impl->original_source);

    render_texture = impl->api.object_new(impl->render_texture_class);
    if (!render_texture) {
        diag_report_unavailable(impl, "RenderTexture-object-new-failed");
        impl->disabled = 1;
        return 0;
    }
    parameters[0] = &width;
    parameters[1] = &height;
    parameters[2] = &depth;
    (void)diag_invoke(impl, impl->render_texture_constructor, render_texture,
                      parameters, &ok);
    if (!ok) {
        diag_report_unavailable(impl, "RenderTexture-constructor-failed");
        impl->disabled = 1;
        return 0;
    }
    created = diag_invoke_zero(impl, impl->render_texture_create_method,
                               render_texture, &ok);
    if (!ok) {
        diag_report_unavailable(impl, "RenderTexture.Create-failed");
        impl->disabled = 1;
        return 0;
    }
    if (created) {
        void *unboxed = impl->api.object_unbox(created);
        if (unboxed) {
            memcpy(&created_value, unboxed, sizeof(created_value));
            if (!created_value) {
                diag_report_unavailable(impl, "RenderTexture.Create-false");
                impl->disabled = 1;
                return 0;
            }
        }
    }
    if (impl->render_texture_filter_mode_setter) {
        int point_filter = 0;
        if (!diag_invoke_one_void(impl, impl->render_texture_filter_mode_setter,
                                  render_texture, &point_filter)) {
            diag_report_unavailable(impl, "RenderTexture-filterMode-failed");
            impl->disabled = 1;
            return 0;
        }
    }
    impl->render_texture = render_texture;
    if (!diag_invoke_one_void(impl, impl->camera_target_setter, camera,
                              render_texture)) {
        diag_report_unavailable(impl, "camera-targetTexture-set-failed");
        impl->disabled = 1;
        return 0;
    }
    impl->camera_touched = 1;
    impl->api.field_set_value_object(presenter, impl->retro_source_field,
                                     render_texture);
    impl->source_touched = 1;
    if (!active) {
        int enable = 1;
        if (!diag_invoke_one_void(impl, impl->game_object_set_active_method,
                                  game_object, &enable)) {
            diag_report_unavailable(impl, "RetroPresentation-activate-failed");
            diag_restore_partial(impl);
            impl->disabled = 1;
            return 0;
        }
        impl->active_touched = 1;
    }
    impl->setup_complete = 1;
    impl->setup_frame = frame;
    (void)fprintf(stderr,
                  "PHASE52_RENDER_TARGET_DIAG setup=PASS requested_world=320x240 "
                  "physical_output=%dx%d source=RetroPresentation.Graphics.Blit "
                  "persistent_settings=unchanged\n",
                  impl->physical_width, impl->physical_height);
    return 1;
}

static int diag_is_playing(diag_impl *impl)
{
    int playing = 0;

    if (!impl || !diag_read_bool(impl, impl->game_manager_is_playing_method,
                                 impl->manager, &playing))
        return -1;
    return playing;
}

static int diag_reapply_target(diag_impl *impl)
{
    int active;
    int enable = 1;

    if (!impl || !impl->setup_complete)
        return 0;
    if (!diag_invoke_one_void(impl, impl->camera_target_setter, impl->camera,
                              impl->render_texture))
        return 0;
    impl->camera_touched = 1;
    impl->api.field_set_value_object(impl->presenter, impl->retro_source_field,
                                     impl->render_texture);
    impl->source_touched = 1;
    if (!diag_read_bool(impl, impl->game_object_active_self_getter,
                        impl->presenter_game_object, &active))
        return 0;
    if (!active) {
        if (!diag_invoke_one_void(impl, impl->game_object_set_active_method,
                                  impl->presenter_game_object, &enable))
            return 0;
        impl->active_touched = 1;
    }
    return 1;
}

static void diag_submit_receipt(diag_impl *impl, uint64_t frame,
                                const char *status)
{
    dfu_render_target_diag_snapshot snapshot;
    int qualified;

    if (!impl || impl->receipt_reported || !impl->setup_complete)
        return;
    if (!diag_read_snapshot(impl, &snapshot))
        return;
    qualified = dfu_render_target_diag_snapshot_qualified(&snapshot);
    dfu_perf_render_graph_note_render_target_diagnostic(
        "GLOBAL_RENDER_320X240", status, DFU_RENDER_TARGET_DIAG_BUILD_ID, frame,
        snapshot.settings_retro_mode, snapshot.forced_retro_mode,
        snapshot.screen_width, snapshot.screen_height,
        snapshot.current_resolution_width, snapshot.current_resolution_height,
        snapshot.ascreen_width, snapshot.ascreen_height,
        snapshot.camera_pixel_width, snapshot.camera_pixel_height,
        snapshot.target_texture_present, snapshot.target_texture_width,
        snapshot.target_texture_height, snapshot.target_identity_match,
        qualified, impl->physical_width, impl->physical_height);
    (void)fprintf(stderr,
                  "PHASE52_RENDER_TARGET_DIAG receipt=%s frame=%llu "
                  "requested_world=320x240 target=%s target_size=%dx%d "
                  "camera_pixels=%dx%d screen=%dx%d current_resolution=%dx%d "
                  "ascreen=%dx%d physical_output=%dx%d "
                  "native_graph=required persistent_settings=unchanged\n",
                  qualified ? "MANAGED_TARGET_QUALIFIED"
                            : "MANAGED_TARGET_NOT_QUALIFIED",
                  (unsigned long long)frame,
                  snapshot.target_texture_present == 1 ? "non-null" : "unknown",
                  snapshot.target_texture_width, snapshot.target_texture_height,
                  snapshot.camera_pixel_width, snapshot.camera_pixel_height,
                  snapshot.screen_width, snapshot.screen_height,
                  snapshot.current_resolution_width,
                  snapshot.current_resolution_height, snapshot.ascreen_width,
                  snapshot.ascreen_height, impl->physical_width,
                  impl->physical_height);
    impl->receipt_reported = 1;
}

void dfu_render_target_diag_init(dfu_render_target_diag *state)
{
    if (state)
        state->implementation = NULL;
}

nxloader_result dfu_render_target_diag_configure(
    dfu_render_target_diag *state, const char *module_path,
    const nxloader_module *module, const char *expected_build_id)
{
    diag_impl *impl;
    diag_managed_api api;
    const char *basename;

    if (!state || !module_path || !module || !expected_build_id)
        return NXLOADER_EINVAL;
    if (state->implementation)
        return NXLOADER_OK;
    basename = strrchr(module_path, '/');
    basename = basename ? basename + 1 : module_path;
    if (strcmp(basename, "libil2cpp.so") != 0 ||
        strcmp(expected_build_id, DFU_RENDER_TARGET_DIAG_BUILD_ID) != 0 ||
        !dfu_file_build_id_matches(module_path, DFU_RENDER_TARGET_DIAG_BUILD_ID)) {
        (void)fprintf(stderr,
                      "PHASE52_RENDER_TARGET_DIAG status=DISABLED "
                      "reason=exact-libil2cpp-identity-mismatch "
                      "persistent_settings=unchanged\n");
        return NXLOADER_EUNSUPPORTED;
    }
    memset(&api, 0, sizeof(api));
    api.domain_get = (diag_domain_get_fn)diag_find_export(
        module, "il2cpp_domain_get");
    api.domain_assembly_open = (diag_domain_assembly_open_fn)diag_find_export(
        module, "il2cpp_domain_assembly_open");
    api.assembly_get_image = (diag_assembly_get_image_fn)diag_find_export(
        module, "il2cpp_assembly_get_image");
    api.class_from_name = (diag_class_from_name_fn)diag_find_export(
        module, "il2cpp_class_from_name");
    api.class_get_method_from_name =
        (diag_class_get_method_from_name_fn)diag_find_export(
            module, "il2cpp_class_get_method_from_name");
    api.class_get_field_from_name =
        (diag_class_get_field_from_name_fn)diag_find_export(
            module, "il2cpp_class_get_field_from_name");
    api.field_get_value = (diag_field_get_value_fn)diag_find_export(
        module, "il2cpp_field_get_value");
    api.field_set_value_object =
        (diag_field_set_value_object_fn)diag_find_export(
            module, "il2cpp_field_set_value_object");
    api.runtime_invoke = (diag_runtime_invoke_fn)diag_find_export(
        module, "il2cpp_runtime_invoke");
    api.object_unbox = (diag_object_unbox_fn)diag_find_export(
        module, "il2cpp_object_unbox");
    api.object_new = (diag_object_new_fn)diag_find_export(
        module, "il2cpp_object_new");
    if (!diag_api_complete(&api)) {
        (void)fprintf(stderr,
                      "PHASE52_RENDER_TARGET_DIAG status=DISABLED "
                      "reason=required-il2cpp-export-missing "
                      "persistent_settings=unchanged\n");
        return NXLOADER_EUNRESOLVED;
    }
    impl = calloc(1, sizeof(*impl));
    if (!impl)
        return NXLOADER_ENOMEM;
    impl->api = api;
    impl->physical_width = -1;
    impl->physical_height = -1;
    state->implementation = impl;
    (void)fprintf(stderr,
                  "PHASE52_RENDER_TARGET_DIAG identity=PASS "
                  "libil2cpp_build_id=%s architecture=main-camera-target-texture "
                  "compositor=RetroPresentation.OnRenderImage "
                  "persistent_settings=unchanged\n",
                  DFU_RENDER_TARGET_DIAG_BUILD_ID);
    return NXLOADER_OK;
}

void dfu_render_target_diag_set_physical_output(dfu_render_target_diag *state,
                                                int width, int height)
{
    diag_impl *impl;

    if (!state || !(impl = state->implementation))
        return;
    impl->physical_width = width;
    impl->physical_height = height;
}

void dfu_render_target_diag_before_render(dfu_render_target_diag *state,
                                          uint64_t frame)
{
    diag_impl *impl;
    int playing;
    int mode = 1;

    if (!state || !(impl = state->implementation) || impl->disabled ||
        impl->restored)
        return;
    if (!impl->setup_complete && !diag_setup(impl, frame))
        return;
    if (!impl->setup_complete)
        return;
    playing = diag_is_playing(impl);
    if (playing <= 0) {
        if (playing == 0)
            dfu_render_target_diag_restore(state);
        return;
    }
    if (!diag_reapply_target(impl)) {
        diag_report_unavailable(impl, "managed-target-reapply-failed");
        dfu_render_target_diag_restore(state);
        impl->disabled = 1;
        return;
    }
    if (!diag_invoke_one_void(impl, impl->settings_retro_mode_setter,
                              impl->settings, &mode)) {
        diag_report_unavailable(impl, "transient-retro-mode-set-failed");
        dfu_render_target_diag_restore(state);
        impl->disabled = 1;
        return;
    }
    impl->mode_forced = 1;
    impl->last_forced_mode = 1;
    impl->last_render_frame = frame;
}

void dfu_render_target_diag_after_render(dfu_render_target_diag *state,
                                         uint64_t frame, int render_return)
{
    diag_impl *impl;
    int mode;
    unsigned frames_waited;

    if (!state || !(impl = state->implementation) || !impl->setup_complete ||
        impl->restored)
        return;
    mode = impl->original_retro_mode;
    if (impl->mode_forced) {
        if (!diag_invoke_one_void(impl, impl->settings_retro_mode_setter,
                                  impl->settings, &mode)) {
            diag_report_unavailable(impl, "transient-retro-mode-restore-failed");
            dfu_render_target_diag_restore(state);
            impl->disabled = 1;
            return;
        }
        impl->mode_forced = 0;
    }
    if (render_return)
        ++impl->successful_render_count;
    frames_waited = frame >= impl->setup_frame
                        ? (unsigned)(frame - impl->setup_frame)
                        : 0u;
    if (!impl->receipt_reported &&
        (impl->successful_render_count >= 2u || frames_waited >= 8u)) {
        diag_submit_receipt(
            impl, frame,
            impl->successful_render_count >= 2u
                ? "MANAGED_TARGET_OBSERVED_AFTER_RENDER"
                : "MANAGED_TARGET_CONFIGURED_NO_COMPLETE_RENDER");
    }
}

void dfu_render_target_diag_restore(dfu_render_target_diag *state)
{
    diag_impl *impl;
    int restore_ok;

    if (!state || !(impl = state->implementation) || impl->restored ||
        (!impl->setup_complete && !impl->camera_touched &&
         !impl->source_touched && !impl->active_touched &&
         !impl->mode_forced))
        return;
    restore_ok = diag_restore_partial(impl);
    if (!restore_ok) {
        impl->disabled = 1;
        if (!impl->restore_failure_reported) {
            impl->restore_failure_reported = 1;
            (void)fprintf(stderr,
                          "PHASE52_RENDER_TARGET_DIAG restore=FAIL "
                          "retry_pending=true persistent_settings=unchanged\n");
        }
        return;
    }
    impl->restored = 1;
    if (!impl->restore_reported) {
        impl->restore_reported = 1;
        (void)fprintf(stderr,
                      "PHASE52_RENDER_TARGET_DIAG restore=PASS "
                      "camera_target=original presenter_source=original "
                      "presenter_active=original retro_mode=original "
                      "persistent_settings=unchanged\n");
    }
}

void dfu_render_target_diag_destroy(dfu_render_target_diag *state)
{
    if (!state)
        return;
    dfu_render_target_diag_restore(state);
    free(state->implementation);
    state->implementation = NULL;
}
