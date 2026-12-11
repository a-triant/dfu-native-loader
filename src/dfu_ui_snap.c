/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "dfu_ui_snap.h"

#include "dfu_travel_region_points.h"
#include "dfu_diagnostics.h"
#include "dfu_input_failure_diagnostics.h"
#include "dfu_loader.h"

#include <math.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define DFU_UI_SNAP_MAX_COMPONENTS 4096u
#define DFU_UI_SNAP_MAX_DEPTH 32u
#define DFU_UI_SNAP_MAX_RESOLVE_ATTEMPTS 120u
#define DFU_UI_SNAP_DIAGNOSTIC_MAX_EVENTS 64u
#define DFU_UI_SNAP_REPEAT_INITIAL_NS UINT64_C(380000000)
#define DFU_UI_SNAP_REPEAT_INTERVAL_NS UINT64_C(110000000)
#define DFU_UI_SNAP_CLASS_REPEAT_INITIAL_NS UINT64_C(300000000)
#define DFU_UI_SNAP_CLASS_REPEAT_INTERVAL_NS UINT64_C(100000000)
#define DFU_UI_SNAP_AUTOMAP_DEADZONE 0.20f
#define DFU_UI_SNAP_TRAVEL_MAP_DEADZONE 0.20f
#define DFU_UI_SNAP_FAST_TRAVEL_STICK_DEADZONE 0.12f
/* The four D-pad direction bits, never 0x0f: bits 0..3 are A/B/X/Y. */
#define DFU_UI_SNAP_FAST_TRAVEL_DPAD_MASK DFU_UI_SNAP_DIRECTION_MASK
/* DaggerfallAutomapWindow.PanelAutomap_OnMouseScroll{Up,Down} passes this
 * exact owner constant to ActionZoom{In,Out}. */
#define DFU_UI_SNAP_AUTOMAP_ZOOM_STEP 0.06f
#define DFU_UI_SNAP_MESSAGE_BOX_YES 3
#define DFU_UI_SNAP_MESSAGE_BOX_NO 4
#define DFU_UI_SNAP_CONFIRMATION_A_MASK 1u
#define DFU_UI_SNAP_CONFIRMATION_B_MASK 2u
#define DFU_UI_SNAP_CONVERSATION_LEFT_COUNT 5
#define DFU_UI_SNAP_CONVERSATION_TONE_COUNT 3
#define DFU_UI_SNAP_CONVERSATION_MAX_SCROLL_STEPS 16384u
#define DFU_UI_SNAP_TALK_OPTION_TELL_ME_ABOUT 1
#define DFU_UI_SNAP_TALK_OPTION_WHERE_IS 2
#define DFU_UI_SNAP_TALK_CATEGORY_LOCATION 1
#define DFU_UI_SNAP_TALK_CATEGORY_PEOPLE 2
#define DFU_UI_SNAP_TALK_CATEGORY_THINGS 3
#define DFU_UI_SNAP_TALK_CATEGORY_WORK 4
#define DFU_UI_SNAP_TALK_TOPIC_LIST_NAME "list_topic"
#define DFU_UI_SNAP_TALK_WHERE_BUTTON_NAME "button_whereis"
#define DFU_UI_SNAP_TRADE_MODE_SELL 1
#define DFU_UI_SNAP_TRADE_MODE_BUY 2
#define DFU_UI_SNAP_TRADE_MODE_REPAIR 3
#define DFU_UI_SNAP_TRADE_MODE_IDENTIFY 4
#define DFU_UI_SNAP_TRADE_MODE_SELL_MAGIC 5
#define DFU_UI_SNAP_NPC_CHOICE_MERCHANT_SERVICE 0
#define DFU_UI_SNAP_NPC_CHOICE_MERCHANT_REPAIR 1
#define DFU_UI_SNAP_NPC_CHOICE_TAVERN 2
#define DFU_UI_SNAP_NPC_CHOICE_GUILD_SERVICE 3
#define DFU_UI_SNAP_NPC_CHOICE_WITCHES 4
#define DFU_UI_SNAP_NPC_CHOICE_NONE (-1)
#define DFU_UI_SNAP_CURSOR_CHOICE_MARGIN 2.0f

/* Startup bisect modes:
 *
 * 0 = Candidate A: production standard-list dispatch disabled;
 * the qualified FOOD path is retained.
 * 1 = managed contract tests: the original observer is enabled.
 * 2 = Candidate B: the standard-list adapter is admitted only by
 * one fresh explicit D-pad/A edge on an exact active picker.
 * 3 = Candidate C: Candidate B admission plus the existing common repeat
 * scheduler and first-edge pointer-hover collapse.
 *
 * The standard-list implementation and state remain in this translation unit
 * in every mode. Only production dispatch changes between the candidates. */
#ifndef DFU_UI_SNAP_PHASE45_STANDARD_LIST_RUNTIME
#define DFU_UI_SNAP_PHASE45_STANDARD_LIST_RUNTIME 1
#endif

#if defined(__GNUC__) || defined(__clang__)
#define DFU_UI_SNAP_MAYBE_UNUSED __attribute__((unused))
#define DFU_UI_SNAP_PHASE45_KEEP __attribute__((used, noinline))
#else
#define DFU_UI_SNAP_MAYBE_UNUSED
#define DFU_UI_SNAP_PHASE45_KEEP
#endif

enum {
    SNAP_INVENTORY_SELECTION_NONE = 0,
    SNAP_INVENTORY_SELECTION_CATEGORY = 1,
    SNAP_INVENTORY_SELECTION_ACTION = 2,
    SNAP_INVENTORY_SELECTION_ITEM = 3,
    SNAP_INVENTORY_SELECTION_EMPTY_ITEM = 4,
};

static int snap_trade_mode_supports_category(int mode)
{
    return mode == DFU_UI_SNAP_TRADE_MODE_SELL ||
           mode == DFU_UI_SNAP_TRADE_MODE_BUY ||
           mode == DFU_UI_SNAP_TRADE_MODE_REPAIR ||
           mode == DFU_UI_SNAP_TRADE_MODE_IDENTIFY ||
           mode == DFU_UI_SNAP_TRADE_MODE_SELL_MAGIC;
}

static int snap_trade_mode_supports_actions(int mode)
{
    return mode == DFU_UI_SNAP_TRADE_MODE_SELL ||
           mode == DFU_UI_SNAP_TRADE_MODE_BUY ||
           mode == DFU_UI_SNAP_TRADE_MODE_REPAIR ||
           mode == DFU_UI_SNAP_TRADE_MODE_IDENTIFY;
}

enum {
    SNAP_INVENTORY_OWNER_NONE = 0,
    SNAP_INVENTORY_OWNER_GENERAL = 1,
    SNAP_INVENTORY_OWNER_ITEM_MAKER = 2,
};

enum {
    SNAP_AUTOMAP_ACTION_NONE = 0,
    SNAP_AUTOMAP_ACTION_MOVE_FORWARD = 1u << 0,
    SNAP_AUTOMAP_ACTION_MOVE_BACKWARD = 1u << 1,
    SNAP_AUTOMAP_ACTION_MOVE_LEFT = 1u << 2,
    SNAP_AUTOMAP_ACTION_MOVE_RIGHT = 1u << 3,
    SNAP_AUTOMAP_ACTION_ROTATE_LEFT = 1u << 4,
    SNAP_AUTOMAP_ACTION_ROTATE_RIGHT = 1u << 5,
    SNAP_AUTOMAP_ACTION_ZOOM_IN = 1u << 6,
    SNAP_AUTOMAP_ACTION_ZOOM_OUT = 1u << 7,
};

enum {
    SNAP_AUTOMAP_OWNER_NONE = 0,
    SNAP_AUTOMAP_OWNER_INTERIOR = 1,
    SNAP_AUTOMAP_OWNER_EXTERIOR = 2,
};

typedef struct snap_vector2 {
    float x;
    float y;
} snap_vector2;

typedef struct snap_rect_value {
    float x;
    float y;
    float width;
    float height;
} snap_rect_value;

typedef struct snap_color_value {
    float r;
    float g;
    float b;
    float a;
} snap_color_value;

typedef struct snap_target_metadata {
    void *listbox;
    int32_t list_index;
    int is_list_row;
} snap_target_metadata;

typedef struct snap_walk {
    dfu_ui_snap_candidate targets[DFU_UI_SNAP_MAX_TARGETS];
    snap_target_metadata metadata[DFU_UI_SNAP_MAX_TARGETS];
    size_t target_count;
    /* ListBox admission is based on the live component tree, not on a
     * guessed rectangle or on whichever row happened to be visible. */
    unsigned listbox_count;
    void *first_listbox;
    int listbox_invalid;
    unsigned visited;
    int overflow;
    /* Wizard/Advanced-only admission of Checkbox/HorizontalSlider targets.
     * Set per-walk by the generic D-pad path; every other collector caller
     * leaves it zero, so those windows can never gain such targets. */
    int admit_controls;
} snap_walk;

typedef struct snap_pointer_clear_walk {
    unsigned visited;
    int overflow;
} snap_pointer_clear_walk;

typedef struct snap_confirmation_choices {
    void *window;
    void *yes_button;
    void *no_button;
    dfu_ui_snap_rect yes_rect;
    dfu_ui_snap_rect no_rect;
    dfu_osk_ui_pointer_contract pointer;
    int pointer_available;
} snap_confirmation_choices;

static const char *const snap_conversation_left_names[
    DFU_UI_SNAP_CONVERSATION_LEFT_COUNT] = {
        "button_tellmeabout",
        "button_categoryLocation",
        "button_categoryPeople",
        "button_categoryThings",
        "button_categoryWork",
    };

static void snap_clear_selection(dfu_ui_snap *state);
static void snap_exit_list_mode(dfu_ui_snap *state);
static void snap_character_forget_selection(dfu_ui_snap *state);
static void snap_character_forget_session(dfu_ui_snap *state);
static void snap_character_mark_child(dfu_ui_snap *state);
static void snap_character_observe_active_window(dfu_ui_snap *state,
                                                 void *window);
static void snap_character_observe_window(dfu_ui_snap *state);
static void snap_character_close_session(dfu_ui_snap *state);
static int snap_character_restore_selection(dfu_ui_snap *state,
                                            void *window);
static void snap_character_remember_selection(dfu_ui_snap *state,
                                              void *window);
static void snap_inventory_forget_selection(dfu_ui_snap *state);
static void snap_inventory_observe_window(dfu_ui_snap *state);
static int snap_inventory_style_kind(const dfu_ui_snap *state,
                                     void *window);
static int snap_inventory_style_window(
    dfu_ui_snap *state, dfu_osk_ui_pointer_contract *contract,
    void **window, void **panel, dfu_ui_snap_rect *usable, int *owner_kind);
static void snap_trade_forget_window(dfu_ui_snap *state);
static void snap_trade_observe_window(dfu_ui_snap *state);
static int snap_trigger_inventory_button(dfu_ui_snap *state, void *button);
static int snap_select_inventory_button(
    dfu_ui_snap *state, void *window,
    const dfu_osk_ui_pointer_contract *contract,
    const dfu_ui_snap_rect *usable, void *button, int selection_kind,
    int index);
static int snap_inventory_first_local_item(
    dfu_ui_snap *state, void *window, void *panel,
    const dfu_ui_snap_rect *usable, void **button_out, int *index_out,
    int *populated_out);
static int snap_inventory_first_scroller_item(
    dfu_ui_snap *state, void *window, void *panel,
    const dfu_ui_snap_rect *usable, void *scroller_field,
    void **button_out, int *index_out, int *populated_out);
static int snap_dispatch_inventory_style_category(
    dfu_ui_snap *state, void *window,
    const dfu_osk_ui_pointer_contract *contract,
    const dfu_ui_snap_rect *usable, int next, int owner_kind);
static void snap_npc_choice_observe_window(dfu_ui_snap *state);
static int snap_npc_choice_child_is_current(dfu_ui_snap *state);
static void snap_phase44_food_list_observe_window(dfu_ui_snap *state)
    DFU_UI_SNAP_MAYBE_UNUSED;
static int snap_phase44_food_list_window(
    dfu_ui_snap *state, dfu_osk_ui_pointer_contract *contract,
    void **window, void **panel, dfu_ui_snap_rect *usable, void **listbox)
    DFU_UI_SNAP_MAYBE_UNUSED;
static int snap_phase44_food_list_find_target(const snap_walk *walk,
                                              void *listbox, int32_t index,
                                              size_t *target_out)
    DFU_UI_SNAP_MAYBE_UNUSED;
static int snap_phase44_food_list_establish_selection(
    dfu_ui_snap *state, void *window, void *panel,
    const dfu_osk_ui_pointer_contract *contract,
    const dfu_ui_snap_rect *usable, void *listbox)
    DFU_UI_SNAP_MAYBE_UNUSED;
static int snap_phase44_food_list_prepare_selection(
    dfu_ui_snap *state, void *window, void *panel,
    const dfu_osk_ui_pointer_contract *contract,
    const dfu_ui_snap_rect *usable, dfu_ui_snap_direction direction,
    snap_walk *walk, int *edge_consumed)
    DFU_UI_SNAP_MAYBE_UNUSED;
static void snap_standard_list_observe_window(dfu_ui_snap *state)
    DFU_UI_SNAP_PHASE45_KEEP;
static int snap_standard_list_probe_button(unsigned button)
    DFU_UI_SNAP_PHASE45_KEEP;
static int snap_standard_list_window(
    dfu_ui_snap *state, dfu_osk_ui_pointer_contract *contract,
    void **window, void **panel, dfu_ui_snap_rect *usable, void **listbox)
    DFU_UI_SNAP_PHASE45_KEEP;
static int snap_listbox_first_enabled_index(dfu_ui_snap *state, void *listbox,
                                             int32_t *index_out);
static int snap_standard_list_establish_selection(
    dfu_ui_snap *state, void *window, void *panel,
    const dfu_osk_ui_pointer_contract *contract,
    const dfu_ui_snap_rect *usable, void *listbox)
    DFU_UI_SNAP_PHASE45_KEEP;
static void snap_npc_choice_note_cursor_moved(dfu_ui_snap *state);
static int snap_npc_choice_handle_a(dfu_ui_snap *state, int down);
static int snap_standard_list_prepare_selection(
    dfu_ui_snap *state, void *window, void *panel,
    const dfu_osk_ui_pointer_contract *contract,
    const dfu_ui_snap_rect *usable, dfu_ui_snap_direction direction,
    snap_walk *walk, int *edge_consumed)
    DFU_UI_SNAP_PHASE45_KEEP;
static int snap_standard_list_b_admit(
    dfu_ui_snap *state, dfu_ui_snap_direction direction, void *window,
    void *panel, const dfu_osk_ui_pointer_contract *contract,
    const dfu_ui_snap_rect *usable, int for_activation)
    DFU_UI_SNAP_MAYBE_UNUSED;
static void snap_automap_observe_window(dfu_ui_snap *state);
static void snap_travel_map_observe_window(dfu_ui_snap *state);
static void snap_observe_modal_window(dfu_ui_snap *state);
static void snap_release_pointer_transition(dfu_ui_snap *state);
static void snap_clear_pointer_hover_suppression(dfu_ui_snap *state,
                                                 int restore_visible);
static void snap_forget_pointer_transition(dfu_ui_snap *state);
static void snap_observe_pointer_transition(dfu_ui_snap *state,
                                             void *input_manager);
static void snap_clear_modal_pointer_state(
    dfu_ui_snap *state, void *panel, const dfu_ui_snap_rect *usable);
static int snap_class_select_window(
    dfu_ui_snap *state, dfu_osk_ui_pointer_contract *contract,
    void **window, void **panel, dfu_ui_snap_rect *usable);
static void *snap_class_listbox_from_walk(const snap_walk *walk);
static int snap_synchronize_class_selection(
    dfu_ui_snap *state, void *window, void *panel,
    const dfu_ui_snap_rect *usable, snap_walk *walk);
static void snap_class_observe_window(dfu_ui_snap *state);
static void snap_pointer_free_observe_window(dfu_ui_snap *state);
static void snap_class_note_cursor_moved(dfu_ui_snap *state);
static int snap_reveal_list_selection(dfu_ui_snap *state, void *listbox,
                                      int32_t selected_index);
static int snap_synchronize_conversation_topic_selection(
    dfu_ui_snap *state, void *window, void *panel,
    const dfu_osk_ui_pointer_contract *contract,
    const dfu_ui_snap_rect *usable, snap_walk *walk);
/* Defined with the generic single-list helpers below; used earlier by the
 * real-pointer-movement handoff in dfu_ui_snap_note_cursor_moved(). */
static void snap_single_list_note_cursor_moved(dfu_ui_snap *state);
static int snap_pointer_in_rect(const dfu_osk_ui_pointer_contract *pointer,
                                const dfu_ui_snap_rect *rect);

static dfu_ui_snap *snap_owner_state;

static void snap_stop_repeat(dfu_ui_snap *state)
{
    if (!state)
        return;
    state->repeat_active = 0;
    state->repeat_class_owned = 0;
    state->repeat_next_ns = 0;
}

typedef struct snap_owner_hook_profile {
    const char *build_id;
    uintptr_t on_gui_vma;
    uintptr_t listbox_draw_vma;
    const unsigned char *on_gui_guard;
    const unsigned char *listbox_draw_guard;
} snap_owner_hook_profile;

static const unsigned char snap_owner_on_gui_guard_stock[
    sizeof(uint32_t)] = {
    0xfe, 0x0f, 0x1e, 0xf8,
};
static const unsigned char snap_owner_listbox_draw_guard_stock[
    sizeof(uint32_t)] = {
    0xe9, 0x23, 0xbb, 0x6d,
};
/* UI323 managed fixes (menu governor guard and FAR identity).
 * The OnGUI prologue opens with `stp x30, x21` plus the same pre-index pair,
 * so it keeps its own guard; the list box prologue is unchanged. */
static const unsigned char snap_owner_on_gui_guard_ui323_20261130[
    sizeof(uint32_t)] = {
    0xfe, 0x57, 0xbe, 0xa9,
};
static const unsigned char snap_owner_listbox_draw_guard_ui323_20261130[
    sizeof(uint32_t)] = {
    0xe9, 0x23, 0xbb, 0x6d,
};
/* UI324 managed fixes. The OnGUI prologue keeps the same shape as
 * UI323; the list box prologue is unchanged. */
static const unsigned char snap_owner_on_gui_guard_ui324_20261130[
    sizeof(uint32_t)] = {
    0xfe, 0x57, 0xbe, 0xa9,
};
static const unsigned char snap_owner_listbox_draw_guard_ui324_20261130[
    sizeof(uint32_t)] = {
    0xe9, 0x23, 0xbb, 0x6d,
};
/* UI325 managed fixes. */
static const unsigned char snap_owner_on_gui_guard_ui325_20261130[
    sizeof(uint32_t)] = {
    0xfe, 0x57, 0xbe, 0xa9,
};
static const unsigned char snap_owner_listbox_draw_guard_ui325_20261130[
    sizeof(uint32_t)] = {
    0xe9, 0x23, 0xbb, 0x6d,
};
/* UI326 managed fixes. */
static const unsigned char snap_owner_on_gui_guard_ui326_20261130[
    sizeof(uint32_t)] = {
    0xfe, 0x57, 0xbe, 0xa9,
};
static const unsigned char snap_owner_listbox_draw_guard_ui326_20261130[
    sizeof(uint32_t)] = {
    0xe9, 0x23, 0xbb, 0x6d,
};
/* The OnGUI prologue became a pre-indexed pair
 * (`stp x30, x21, [sp, #-32]!`) because the method now keeps x21 live across
 * its body. The hook trampoline must plant x21 into the slot that the exact
 * epilogue will restore, so admission for this shape is its own guard. */
static const unsigned char snap_owner_on_gui_guard_stp_x21[
    sizeof(uint32_t)] = {
    0xfe, 0x57, 0xbe, 0xa9,
};
static const unsigned char snap_owner_on_gui_guard_clean[
    sizeof(uint32_t)] = {
    0xfe, 0x0f, 0x1e, 0xf8,
};
static const unsigned char snap_owner_listbox_draw_guard_clean[
    sizeof(uint32_t)] = {
    0xe9, 0x23, 0xbb, 0x6d,
};
static const unsigned char snap_owner_on_gui_guard_terrain_solid_albedo[
    sizeof(uint32_t)] = {
    0xfe, 0x0f, 0x1e, 0xf8,
};
static const unsigned char snap_owner_listbox_draw_guard_terrain_solid_albedo[
    sizeof(uint32_t)] = {
    0xe9, 0x23, 0xbb, 0x6d,
};
static const unsigned char snap_owner_on_gui_guard_terrain_solid_albedo_release_equivalent[
    sizeof(uint32_t)] = {
    0xfe, 0x0f, 0x1e, 0xf8,
};
static const unsigned char snap_owner_listbox_draw_guard_terrain_solid_albedo_release_equivalent[
    sizeof(uint32_t)] = {
    0xe9, 0x23, 0xbb, 0x6d,
};
static const unsigned char snap_owner_on_gui_guard_rk3326_low_end_renderer[
    sizeof(uint32_t)] = {
    0xfe, 0x0f, 0x1e, 0xf8,
};
static const unsigned char snap_owner_listbox_draw_guard_rk3326_low_end_renderer[
    sizeof(uint32_t)] = {
    0xe9, 0x23, 0xbb, 0x6d,
};
static const unsigned char snap_owner_on_gui_guard_rk3326_hybrid_nature_distance_tiers[
    sizeof(uint32_t)] = {
    0xfe, 0x0f, 0x1e, 0xf8,
};
static const unsigned char snap_owner_listbox_draw_guard_rk3326_hybrid_nature_distance_tiers[
    sizeof(uint32_t)] = {
    0xe9, 0x23, 0xbb, 0x6d,
};
static const unsigned char snap_owner_on_gui_guard_rk3326_hybrid_nature_distance_tiers_visibility_diagnostic[
    sizeof(uint32_t)] = {
    0xfe, 0x0f, 0x1e, 0xf8,
};
static const unsigned char snap_owner_listbox_draw_guard_rk3326_hybrid_nature_distance_tiers_visibility_diagnostic[
    sizeof(uint32_t)] = {
    0xe9, 0x23, 0xbb, 0x6d,
};
static const unsigned char snap_owner_on_gui_guard_rk3326_hybrid_nature_distance_tiers_visibility_snapshot_only[
    sizeof(uint32_t)] = {
    0xfe, 0x0f, 0x1e, 0xf8,
};
static const unsigned char snap_owner_listbox_draw_guard_rk3326_hybrid_nature_distance_tiers_visibility_snapshot_only[
    sizeof(uint32_t)] = {
    0xe9, 0x23, 0xbb, 0x6d,
};
static const unsigned char snap_owner_on_gui_guard_runtime_v2_global_array_clean_performance[
    sizeof(uint32_t)] = {
    0xfe, 0x0f, 0x1e, 0xf8,
};
static const unsigned char snap_owner_listbox_draw_guard_runtime_v2_global_array_clean_performance[
    sizeof(uint32_t)] = {
    0xe9, 0x23, 0xbb, 0x6d,
};
static const unsigned char snap_owner_on_gui_guard_runtime_v2_array_perf_diagnostics[
    sizeof(uint32_t)] = {
    0xfe, 0x0f, 0x1e, 0xf8,
};
static const unsigned char snap_owner_listbox_draw_guard_runtime_v2_array_perf_diagnostics[
    sizeof(uint32_t)] = {
    0xe9, 0x23, 0xbb, 0x6d,
};
static const unsigned char snap_owner_on_gui_guard_runtime_v2_array_activation_diagnostics[
    sizeof(uint32_t)] = {
    0xfe, 0x0f, 0x1e, 0xf8,
};
static const unsigned char snap_owner_listbox_draw_guard_runtime_v2_array_activation_diagnostics[
    sizeof(uint32_t)] = {
    0xe9, 0x23, 0xbb, 0x6d,
};
static const unsigned char snap_owner_on_gui_guard_runtime_v2_array_slot_reject_reasons_diagnostics[
    sizeof(uint32_t)] = {
    0xfe, 0x0f, 0x1e, 0xf8,
};
static const unsigned char snap_owner_listbox_draw_guard_runtime_v2_array_slot_reject_reasons_diagnostics[
    sizeof(uint32_t)] = {
    0xe9, 0x23, 0xbb, 0x6d,
};
static const unsigned char snap_owner_on_gui_guard_runtime_v2_array_freeze_isolation_clean_runtime[
    sizeof(uint32_t)] = {
    0xfe, 0x0f, 0x1e, 0xf8,
};
static const unsigned char snap_owner_listbox_draw_guard_runtime_v2_array_freeze_isolation_clean_runtime[
    sizeof(uint32_t)] = {
    0xe9, 0x23, 0xbb, 0x6d,
};
static const unsigned char snap_owner_on_gui_guard_runtime_v2_array_source_selector_diagnostic[
    sizeof(uint32_t)] = {
    0xfe, 0x0f, 0x1e, 0xf8,
};
static const unsigned char snap_owner_listbox_draw_guard_runtime_v2_array_source_selector_diagnostic[
    sizeof(uint32_t)] = {
    0xe9, 0x23, 0xbb, 0x6d,
};
static const unsigned char snap_owner_on_gui_guard_runtime_v2_compact_device_generated[
    sizeof(uint32_t)] = {
    0xfe, 0x0f, 0x1d, 0xf8,
};
static const unsigned char snap_owner_listbox_draw_guard_runtime_v2_compact_device_generated[
    sizeof(uint32_t)] = {
    0xe9, 0x23, 0xbb, 0x6d,
};
/* Family 351 (UI277) builds InputManager.OnGUI with a different prologue:
 * the cursor/diagnostic edits moved the first instruction off the shared
 * stp_x21 guard.  Keep the exact owner bytes for this family only. */
static const unsigned char snap_owner_on_gui_guard_ui277[
    sizeof(uint32_t)] = {
    0xeb, 0x2b, 0xbc, 0x6d,
};

/* These are exact-owner profiles.  The clean-performance and terrain
 * diagnostic families have the same guarded method prologues as stock, but
 * their libil2cpp Build IDs and method VMAs are different.  Never admit an
 * unprofiled owner build. */
static const snap_owner_hook_profile snap_owner_hook_profiles[] = {
    {
        "cc72326dbdd256d9043b0690a3da85eea77f0cda",
        UINT64_C(0x1e57dd8),
        UINT64_C(0x1f88744),
        snap_owner_on_gui_guard_stock,
        snap_owner_listbox_draw_guard_stock,
    },
    {
        "9e9ba881a0c4915fef63553376b8adb7b7a94b12",
        UINT64_C(0x1edd578),
        UINT64_C(0x200dee4),
        snap_owner_on_gui_guard_clean,
        snap_owner_listbox_draw_guard_clean,
    },
    {
        "18fb27e4b54f4ff4cbfe53dc7ef47f7b48f2aa43",
        UINT64_C(0x1f4d0e8),
        UINT64_C(0x2098530),
        snap_owner_on_gui_guard_terrain_solid_albedo,
        snap_owner_listbox_draw_guard_terrain_solid_albedo,
    },
    {
        "6e5e6c54a64a50fea6a582ddce3e18164d732630",
        UINT64_C(0x1eedaec),
        UINT64_C(0x201e464),
        snap_owner_on_gui_guard_terrain_solid_albedo_release_equivalent,
        snap_owner_listbox_draw_guard_terrain_solid_albedo_release_equivalent,
    },
    {
        "29452bdd4e42b91bc84b16fa6e472b0ac2b41ff3",
        UINT64_C(0x1edeedc),
        UINT64_C(0x200f848),
        snap_owner_on_gui_guard_rk3326_low_end_renderer,
        snap_owner_listbox_draw_guard_rk3326_low_end_renderer,
    },
    {
        "6e46360696292ae0c98934b1fd39f8e6feac9d60",
        UINT64_C(0x1f1b1c0),
        UINT64_C(0x205f460),
        snap_owner_on_gui_guard_rk3326_hybrid_nature_distance_tiers,
        snap_owner_listbox_draw_guard_rk3326_hybrid_nature_distance_tiers,
    },
    {
        "b13c267368e676ad52bc819406dbf24376ace681",
        UINT64_C(0x1f2e6e4),
        UINT64_C(0x2073304),
        snap_owner_on_gui_guard_rk3326_hybrid_nature_distance_tiers_visibility_diagnostic,
        snap_owner_listbox_draw_guard_rk3326_hybrid_nature_distance_tiers_visibility_diagnostic,
    },
    {
        "b3162804bd4b0cc48d2428482079c1b1aa14842b",
        UINT64_C(0x1f23150),
        UINT64_C(0x20673f0),
        snap_owner_on_gui_guard_rk3326_hybrid_nature_distance_tiers_visibility_snapshot_only,
        snap_owner_listbox_draw_guard_rk3326_hybrid_nature_distance_tiers_visibility_snapshot_only,
    },
    {
        "2628edf59eedf45ff5bb29237aaeab13c4e66852",
        UINT64_C(0x1f4c5a8),
        UINT64_C(0x2090848),
        snap_owner_on_gui_guard_runtime_v2_global_array_clean_performance,
        snap_owner_listbox_draw_guard_runtime_v2_global_array_clean_performance,
    },
    {
        "208f7c67c04fe29633c1c0374943d71468a4aca9",
        UINT64_C(0x1f61774),
        UINT64_C(0x20a6394),
        snap_owner_on_gui_guard_runtime_v2_array_perf_diagnostics,
        snap_owner_listbox_draw_guard_runtime_v2_array_perf_diagnostics,
    },
    {
        "196eb5ab4a5e790da1b9dff0e7fdc16b26c158c7",
        UINT64_C(0x1f61db0),
        UINT64_C(0x20a69d0),
        snap_owner_on_gui_guard_runtime_v2_array_activation_diagnostics,
        snap_owner_listbox_draw_guard_runtime_v2_array_activation_diagnostics,
    },
    {
        "0dda2d332107dbd3c49b83ebc458518b6a156602",
        UINT64_C(0x1f62110),
        UINT64_C(0x20a6d30),
        snap_owner_on_gui_guard_runtime_v2_array_slot_reject_reasons_diagnostics,
        snap_owner_listbox_draw_guard_runtime_v2_array_slot_reject_reasons_diagnostics,
    },
    {
        "bdc784e1638fdcf5ae6b3675170afbb528d169bb",
        UINT64_C(0x1f4d658),
        UINT64_C(0x20918f8),
        snap_owner_on_gui_guard_runtime_v2_array_freeze_isolation_clean_runtime,
        snap_owner_listbox_draw_guard_runtime_v2_array_freeze_isolation_clean_runtime,
    },
    {
        "bed18d88ea9a6ddaf7f3e7296b1ae716882a02f5",
        UINT64_C(0x1f682b0),
        UINT64_C(0x20ac57c),
        snap_owner_on_gui_guard_stock,
        snap_owner_listbox_draw_guard_stock,
    },
    {
        "0ec9d70cc76d36122cd8488d4eef0547090c58d1",
        UINT64_C(0x1f6965c),
        UINT64_C(0x20ad940),
        snap_owner_on_gui_guard_stock,
        snap_owner_listbox_draw_guard_stock,
    },
    /* This exact owner keeps the established entry instructions,
     * but its rebuilt IL2CPP image moved both methods. The new VMAs were
     * read from the matching debug sidecar and checked against the APK ELF. */
    {
        "dacccd426987629e734e456d0bca44a5bdbba226",
        UINT64_C(0x1f6b3f4),
        UINT64_C(0x20af6d8),
        snap_owner_on_gui_guard_stock,
        snap_owner_listbox_draw_guard_stock,
    },
    /* This Runtime V2 production IL2CPP image has its own exact Build ID and
     * relocated methods.  The VMAs come from its matching debug sidecar; the
     * entry instructions were checked against the APK's stripped ELF. */
    {
        "090f1f62a705f1f4dd25e6745975b3827d1ad330",
        UINT64_C(0x1f6ac40),
        UINT64_C(0x20aef24),
        snap_owner_on_gui_guard_stock,
        snap_owner_listbox_draw_guard_stock,
    },
    {
        "475cc023d21c19cd84d201c0e30af54ba888205d",
        UINT64_C(0x1f7a998),
        UINT64_C(0x20bed60),
        snap_owner_on_gui_guard_stock,
        snap_owner_listbox_draw_guard_stock,
    },
    /* These two later Runtime V2 owners have separate generated IL2CPP
     * identities and relocated methods.  Their VMAs are qualified against
     * their exact matching debug sidecars and APK ELFs. */
    {
        "5efcf5f4141a3a983c1d145b5da5b8898aa8f00f",
        UINT64_C(0x1f8183c),
        UINT64_C(0x20c5b2c),
        snap_owner_on_gui_guard_stock,
        snap_owner_listbox_draw_guard_stock,
    },
    {
        "6c0af4c64f6836040dc0d2abe13ecce728156322",
        UINT64_C(0x1f80b80),
        UINT64_C(0x20c4e64),
        snap_owner_on_gui_guard_stock,
        snap_owner_listbox_draw_guard_stock,
    },
    {
        "511e77b01e6543df0d99e9fff4ba5f774aaf490d",
        UINT64_C(0x1fced38),
        UINT64_C(0x211328c),
        snap_owner_on_gui_guard_stock,
        snap_owner_listbox_draw_guard_stock,
    },
    {
        "cf4efe5bd89751ea1c995a47ef3923817424b9f9",
        UINT64_C(0x1fd7e88),
        UINT64_C(0x211c3dc),
        snap_owner_on_gui_guard_stock,
        snap_owner_listbox_draw_guard_stock,
    },
    {
        "422e879d8543c87c10b22db8dfbbee62ebf1ce37",
        UINT64_C(0x1fd8050),
        UINT64_C(0x211c5a4),
        snap_owner_on_gui_guard_stock,
        snap_owner_listbox_draw_guard_stock,
    },
    {
        "57fed6d0a09c96acd6b2e1f602833de3e0e0d754",
        UINT64_C(0x1fdaf4c),
        UINT64_C(0x211f4a0),
        snap_owner_on_gui_guard_stock,
        snap_owner_listbox_draw_guard_stock,
    },
    {
        "9e2ce512d583535bcadbc9e33882ba1ce8ac2e6e",
        UINT64_C(0x1fdb950),
        UINT64_C(0x211fea4),
        snap_owner_on_gui_guard_stock,
        snap_owner_listbox_draw_guard_stock,
    },
    {
        "06bdb8399b4d71f30e0a096ea1def561c5ac1ba4",
        UINT64_C(0x1fde654),
        UINT64_C(0x2122ba8),
        snap_owner_on_gui_guard_stock,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Queue-fix FAR diagnostic IL2CPP identity.  This Build ID differs from
     * 165447; these method VMAs and entry words were checked against this
     * APK's matching debug sidecar and stripped ELF. */
    {
        "e154c3c8f0a9c259d3804286a917f20298c2fa20",
        UINT64_C(0x1fde654),
        UINT64_C(0x2122ba8),
        snap_owner_on_gui_guard_stock,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Exact climate-refresh FAR family.  These symbol VMAs and prologues were
     * read from its matching debug sidecar and confirmed in the APK ELF. */
    {
        "1b4636e11e6b17c2f6bed07c050359c0b89a163e",
        UINT64_C(0x1fde610),
        UINT64_C(0x2122b64),
        snap_owner_on_gui_guard_stock,
        snap_owner_listbox_draw_guard_stock,
    },
    /* BOOKAL02 diagnostic IL2CPP identity.  The exact matching sidecar
     * supplies these VMAs; both entry words were checked in the APK ELF. */
    {
        "3bcaf66db3cbe7db9d02e309b6e33d96f4bc92ae",
        UINT64_C(0x1ff6a9c),
        UINT64_C(0x2129600),
        snap_owner_on_gui_guard_stock,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Final six-RMB diagnostic IL2CPP identity.  The matching sidecar and
     * stripped APK ELF agree on both method VMAs and entry words. */
    {
        "b03c25667de5814585418e0e166157ceb2fac687",
        UINT64_C(0x1ff743c),
        UINT64_C(0x2129fa0),
        snap_owner_on_gui_guard_stock,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Mesh-stage six-RMB diagnostic IL2CPP identity.  Its matching debug
     * sidecar and APK ELF prove these exact VMAs and entry words. */
    {
        "c51d2871cbef432d7e1da3d6b1a13d1ca150c389",
        UINT64_C(0x1ffc328),
        UINT64_C(0x212ee8c),
        snap_owner_on_gui_guard_stock,
        snap_owner_listbox_draw_guard_stock,
    },
    /* FAR UV parity candidate: these VMAs and prologues were re-derived from
     * its matching IL2CPP debug sidecar and verified against the APK ELF. */
    {
        "e30ff90ca35fdcbd2495712f0ac7f63a1719a7b2",
        UINT64_C(0x1ffcd88),
        UINT64_C(0x212f8ec),
        snap_owner_on_gui_guard_stock,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Runtime Cooker POC IL2CPP identity.  The exact APK and matching debug
     * sidecar agree on these VMAs; both entry words match their hook guards. */
    {
        "44a0d61719040fe83fc1adcbff1d549a0057dbb7",
        UINT64_C(0x2037ec8),
        UINT64_C(0x216aa2c),
        snap_owner_on_gui_guard_stock,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Arena2-backed Runtime Cooker POC has a distinct generated IL2CPP
     * identity; these method VMAs and entry words were verified in its APK. */
    {
        "034f91c27684f6b6349a500837ab6a9f6184544f",
        UINT64_C(0x203865c),
        UINT64_C(0x216b1d8),
        snap_owner_on_gui_guard_stock,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Exact 092309_463 cooker POC identity. Debug sidecar symbols and the
     * stripped APK confirm these VMAs; both guarded prologue words match. */
    {
        "ed32903d829b9b7a98fcbb9944ec3eb13b65a087",
        UINT64_C(0x204c0d8),
        UINT64_C(0x217ec54),
        snap_owner_on_gui_guard_stock,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Clean device-cache POC IL2CPP identity. Exact sidecar symbols and APK
     * disassembly prove these VMAs and the two guarded prologues. */
    {
        "3cf5270707828f9617eaa3acf730a20b61718d8e",
        UINT64_C(0x2092b28),
        UINT64_C(0x21c5854),
        snap_owner_on_gui_guard_stock,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Array activation/Optimization Manager diagnostic IL2CPP identity.
     * Matching APK and Bee sidecar agree on these symbols and guarded entry
     * words. */
    {
        "d4744c01f75be2ecf95db21cb8bef3e190f17629",
        UINT64_C(0x209bfa0),
        UINT64_C(0x21ceccc),
        snap_owner_on_gui_guard_stock,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Corrected Array runtime diagnostic IL2CPP identity. Its method VMAs
     * come from the matching Bee sidecar and its entry words were verified in
     * the exact APK ELF. */
    {
        "ef2f7f28e4a5d47be7a20ea391f2bc732413c1eb",
        UINT64_C(0x209ea74),
        UINT64_C(0x21d17a0),
        snap_owner_on_gui_guard_stock,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Exact 102442 Array diagnostic IL2CPP identity. Method VMAs are from its
     * Build-ID-matched Bee sidecar; both first-word guards were checked in the
     * APK's stripped AArch64 ELF. */
    {
        "b9fbae095326b36c8291957723d29514022e2e9c",
        UINT64_C(0x209f500),
        UINT64_C(0x21d222c),
        snap_owner_on_gui_guard_stock,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Exact 151213 Array diagnostic IL2CPP identity. The matching Bee
     * sidecar and stripped APK ELF confirm these method VMAs and entry guards. */
    {
        "b752c59eccca0e08f67d87a558e8b063565bd547",
        UINT64_C(0x20a0df4),
        UINT64_C(0x21d3b20),
        snap_owner_on_gui_guard_stock,
        snap_owner_listbox_draw_guard_stock,
    },
    {
        "3a32506486c338086d9d325f729a726a4f7268ca",
        UINT64_C(0x208c410),
        UINT64_C(0x21bf13c),
        snap_owner_on_gui_guard_runtime_v2_array_source_selector_diagnostic,
        snap_owner_listbox_draw_guard_runtime_v2_array_source_selector_diagnostic,
    },
    /* Compact V2 IL2CPP identity.  The matching Build output supplies both
     * method VMAs; the APK ELF confirms each exact four-byte entry guard. */
    {
        "f1063b9ce8c840db81fea57105ff36322cd74dd2",
        UINT64_C(0x207f3ac),
        UINT64_C(0x21dfc74),
        snap_owner_on_gui_guard_runtime_v2_compact_device_generated,
        snap_owner_listbox_draw_guard_runtime_v2_compact_device_generated,
    },
    /* The corrected full-manager Compact V2 APK has a separate IL2CPP
     * identity and independently derived method VMAs. Its OnGUI prologue
     * reserves 32 bytes; do not inherit the earlier revision's's 48-byte frame. */
    {
        "5592e120e23014264cc68f5bb1f64028adab0a09",
        UINT64_C(0x20ad3b4),
        UINT64_C(0x21e0334),
        snap_owner_on_gui_guard_stock,
        snap_owner_listbox_draw_guard_stock,
    },
    /* RMB-major Compact V2 build. Its exact Build-ID-matched Bee
     * symbols and APK entry bytes qualify a 32-byte OnGUI frame and the
     * unchanged ListBox.Draw entry word at new VMAs. */
    {
        "5577054050a3b12de1b7e040ef30020bc369ad5b",
        UINT64_C(0x20b8434),
        UINT64_C(0x21eb3b4),
        snap_owner_on_gui_guard_stock,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Exact APK and matching debug ELF independently checked. */
    {
        "d67ca4eac18a04e370bff949c61f8f51d641a4b7",
        UINT64_C(0x20bc720),
        UINT64_C(0x21ef6a0),
        snap_owner_on_gui_guard_stock,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Exact APK metadata, unwind and matching debug symbols. */
    {
        "d8c6cee859c3886cd4346839e3aa0aceabdc2ab8",
        UINT64_C(0x20bef74),
        UINT64_C(0x21f1ef4),
        snap_owner_on_gui_guard_stock,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Exact APK metadata, unwind and matching debug symbols. */
    {
        "4a056107931845db386e76a9d9c80cbe3112772f",
        UINT64_C(0x20bf0c0),
        UINT64_C(0x21f2040),
        snap_owner_on_gui_guard_stock,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Exact APK metadata, unwind and matching debug symbols. */
    {
        "dfa030ed77f7ad3cb683121d8dd89f25ae8390f0",
        UINT64_C(0x20c057c),
        UINT64_C(0x21f34fc),
        snap_owner_on_gui_guard_stock,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Exact APK metadata, unwind and matching debug symbols. */
    {
        "688f3046e85ea099bfd313cf1e570394be1ac16a",
        UINT64_C(0x20c618c),
        UINT64_C(0x21f910c),
        snap_owner_on_gui_guard_stock,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Exact APK metadata, unwind and matching debug symbols. */
    {
        "fbd8cf68ec1f7b106eb58d67ffdd1d09610ac26c",
        UINT64_C(0x20d22fc),
        UINT64_C(0x220527c),
        snap_owner_on_gui_guard_stock,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Exact APK metadata, unwind and matching debug symbols. */
    {
        "c876924e1bffac2dc197d6f809b7cebf9e8c4800",
        UINT64_C(0x20d5ad8),
        UINT64_C(0x2208a58),
        snap_owner_on_gui_guard_stock,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Exact APK metadata, unwind and matching debug symbols. */
    {
        "9860d1a77df1371010e26958460f546b1a36160c",
        UINT64_C(0x20d5c60),
        UINT64_C(0x2208be0),
        snap_owner_on_gui_guard_stock,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Exact family-60 APK metadata, unwind and matching debug symbols. */
    {
        "3997400cd45218a72824e0cd0149135ed9e6958b",
        UINT64_C(0x20de0f8),
        UINT64_C(0x2211078),
        snap_owner_on_gui_guard_stock,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Exact new APK metadata + matching symbols + guarded entries. */
    {
        "6ca4fd4a2d91076aabf63929de0eff201b6c71fb",
        UINT64_C(0x20f64b0),
        UINT64_C(0x22421c0),
        snap_owner_on_gui_guard_stock,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Dormant DFU_MEMORY_COUNTERS diagnostic build. Same stock
     * method prologues, new exact libil2cpp VMAs. */
    {
        "59970449650f8dcd2e983d969b2dd5e5294caa83",
        UINT64_C(0x20e94dc),
        UINT64_C(0x221c45c),
        snap_owner_on_gui_guard_stock,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Dormant DFU_MEMORY_SNAPSHOT diagnostic build. */
    {
        "cd40db6bae289bd8946034f167e8ad3162816fd2",
        UINT64_C(0x20eb6c0),
        UINT64_C(0x221e640),
        snap_owner_on_gui_guard_stock,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Dormant stale-reader release build. Same stock method
     * prologues, new exact libil2cpp VMAs. */
    {
        "1b9d30e36ff9f6ef7f640636a83edf4ebd270fe0",
        UINT64_C(0x20eb748),
        UINT64_C(0x221e6c8),
        snap_owner_on_gui_guard_stock,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Dormant Arena2 storage-policy experiment build. */
    {
        "411af2531d6e27e8bfbd7f81a8cfe7138940b3c4",
        UINT64_C(0x20ec660),
        UINT64_C(0x221f5e0),
        snap_owner_on_gui_guard_stock,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Dormant 16-bit texture-memory experiment build. */
    {
        "a62d7f7e08a4b171cefdcf8fc81939da9a2d5f8b",
        UINT64_C(0x20ecc88),
        UINT64_C(0x221fc08),
        snap_owner_on_gui_guard_stock,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Dormant external-cache ASTC probe build. */
    {
        "c08111afdd85247235c8771f07b8f884829fd3a0",
        UINT64_C(0x20f2218),
        UINT64_C(0x2225198),
        snap_owner_on_gui_guard_stock,
        snap_owner_listbox_draw_guard_stock,
    },
    /* ASTC probe rebuild with world alphaIndex/miss diagnostics. */
    {
        "556a6cb6316ab12bca7b86ea8689217b6c7999fe",
        UINT64_C(0x20f2d54),
        UINT64_C(0x2225cd4),
        snap_owner_on_gui_guard_stock,
        snap_owner_listbox_draw_guard_stock,
    },
    /* On-device ASTC texture job build. */
    {
        "8ab6d76208dc5249408e746149d944468e15abfc",
        UINT64_C(0x2112b48),
        UINT64_C(0x225e858),
        snap_owner_on_gui_guard_stock,
        snap_owner_listbox_draw_guard_stock,
    },
    /* In-process native ASTC plugin build. */
    {
        "522cd98e115a735c7add0f68f7b4f6d4f3245094",
        UINT64_C(0x2114008),
        UINT64_C(0x225fd18),
        snap_owner_on_gui_guard_stock,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Texture UI, dependency and prepare-all build. */
    {
        "0a329c13ed08e9d038619ac42891e3bda28956cd",
        UINT64_C(0x211b9fc),
        UINT64_C(0x226770c),
        snap_owner_on_gui_guard_stock,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Temperate city scope build. */
    {
        "b85380617e3ff9cb4924a9eed7c3195d5e695a6c",
        UINT64_C(0x211ba08),
        UINT64_C(0x2267718),
        snap_owner_on_gui_guard_stock,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Complete texture UI, dedup and resumable city build. */
    {
        "8b919392e35540999f3ece943fe337beb5cd3266",
        UINT64_C(0x211c8cc),
        UINT64_C(0x22685dc),
        snap_owner_on_gui_guard_stock,
        snap_owner_listbox_draw_guard_stock,
    },
    /* ASTC toggle, preset/block selectors and reordered root menu.
     * OnGUI now saves x21 as well as x30 in its prologue. */
    {
        "5efa0b3820de60d26cc14753e204d9311c7ab959",
        UINT64_C(0x211f554),
        UINT64_C(0x226b2d0),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Optimization Manager rework. The OnGUI prologue keeps the
     * `stp x30, x21, [sp, #-32]!` pair shape, so the trampoline contract and
     * the planted x21 slot are unchanged; only the VMAs move. */
    {
        "65eeb6d0341888367c227226c4503d2182ec0cba",
        UINT64_C(0x2132abc),
        UINT64_C(0x227e838),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Menu cleanup. The OnGUI prologue keeps the
     * `stp x30, x21, [sp, #-32]!` pair shape, so the trampoline contract and
     * the planted x21 slot are unchanged; only the VMAs move. */
    {
        "e5b4151cc47f3cd93b1fc61bf3f4b75b31471972",
        UINT64_C(0x2131dec),
        UINT64_C(0x227db68),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Root prepare-all, variant gates. The OnGUI prologue keeps the
     * `stp x30, x21, [sp, #-32]!` pair shape, so the trampoline contract and
     * the planted x21 slot are unchanged; only the VMAs move. */
    {
        "438c8ebff97866778ea44cf83eadc928ccf49df4",
        UINT64_C(0x2132d48),
        UINT64_C(0x227eac4),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Back-row restore, preset persistence, marquee. The OnGUI prologue keeps the
     * `stp x30, x21, [sp, #-32]!` pair shape, so the trampoline contract and
     * the planted x21 slot are unchanged; only the VMAs move. */
    {
        "6c594ed5ea2c173e836a5f14738f55bfd6caa7de",
        UINT64_C(0x2133090),
        UINT64_C(0x227ee0c),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Full FAR stage and transaction result. The OnGUI prologue keeps the
     * `stp x30, x21, [sp, #-32]!` pair shape, so the trampoline contract and
     * the planted x21 slot are unchanged; only the VMAs move. */
    {
        "ac49f816ee2724e5bdd98d013eca579bdd86e410",
        UINT64_C(0x21330b8),
        UINT64_C(0x227ee34),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* FAR pipeline token retained until the full start. The OnGUI prologue keeps the
     * `stp x30, x21, [sp, #-32]!` pair shape, so the trampoline contract and
     * the planted x21 slot are unchanged; only the VMAs move. */
    {
        "180451c4ab1b33d217dd284b175e8ee98ddcc22d",
        UINT64_C(0x21330c0),
        UINT64_C(0x227ee3c),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* FAR checkpoint binds to the source Array. The OnGUI prologue keeps the
     * `stp x30, x21, [sp, #-32]!` pair shape, so the trampoline contract and
     * the planted x21 slot are unchanged; only the VMAs move. */
    {
        "a84080c6c68be215d7e2de689d7ff12681647fdb",
        UINT64_C(0x2133508),
        UINT64_C(0x227f284),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* FAR coordinator continues across RMBs. The OnGUI prologue keeps the
     * `stp x30, x21, [sp, #-32]!` pair shape, so the trampoline contract and
     * the planted x21 slot are unchanged; only the VMAs move. */
    {
        "b84db98958e1f9375735e0c16accc6269be92553",
        UINT64_C(0x2133794),
        UINT64_C(0x227f510),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Cancelled transaction result and counters. The OnGUI prologue keeps the
     * `stp x30, x21, [sp, #-32]!` pair shape, so the trampoline contract and
     * the planted x21 slot are unchanged; only the VMAs move. */
    {
        "000755211d03c451af04c1051eda493f844be8f4",
        UINT64_C(0x2133818),
        UINT64_C(0x227f594),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* FAR start distance and parent-row restore. The OnGUI prologue keeps the
     * `stp x30, x21, [sp, #-32]!` pair shape, so the trampoline contract and
     * the planted x21 slot are unchanged; only the VMAs move. */
    {
        "8003d61118ebfeeed82cfa04016adfad437a1ac6",
        UINT64_C(0x2134de0),
        UINT64_C(0x2280b5c),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Block-wide no-renderer fast path. The OnGUI prologue keeps the
     * `stp x30, x21, [sp, #-32]!` pair shape, so the trampoline contract and
     * the planted x21 slot are unchanged; only the VMAs move. */
    {
        "eda60bb05b129a6daf62e96df26ab835c9ceda60",
        UINT64_C(0x2134f38),
        UINT64_C(0x2280cb4),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Cancelled result and 10 ms cook slice. The OnGUI prologue keeps the
     * `stp x30, x21, [sp, #-32]!` pair shape, so the trampoline contract and
     * the planted x21 slot are unchanged; only the VMAs move. */
    {
        "f96c15cef5aa1718bea4990512ccf87cf5fde103",
        UINT64_C(0x21350fc),
        UINT64_C(0x2280e78),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Condition material and texture identity cache. The OnGUI prologue keeps the
     * `stp x30, x21, [sp, #-32]!` pair shape, so the trampoline contract and
     * the planted x21 slot are unchanged; only the VMAs move. */
    {
        "3e27d7b4e6396fb917347cd2b46e81ea06f1c096",
        UINT64_C(0x2136284),
        UINT64_C(0x2282000),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* SetClimate split diagnostics. The OnGUI prologue keeps the
     * `stp x30, x21, [sp, #-32]!` pair shape, so the trampoline contract and
     * the planted x21 slot are unchanged; only the VMAs move. */
    {
        "af4e95591ec437b1f225eddc143c8a9af17750a7",
        UINT64_C(0x21365f8),
        UINT64_C(0x2282374),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Cook validates explicit climate materials. The OnGUI prologue keeps the
     * `stp x30, x21, [sp, #-32]!` pair shape, so the trampoline contract and
     * the planted x21 slot are unchanged; only the VMAs move. */
    {
        "e8d881abb256c8e430097e2c8eb19adabe9e6a88",
        UINT64_C(0x2136830),
        UINT64_C(0x22825ac),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Material identity rejection diagnostics. The OnGUI prologue keeps the
     * `stp x30, x21, [sp, #-32]!` pair shape, so the trampoline contract and
     * the planted x21 slot are unchanged; only the VMAs move. */
    {
        "f8794b30ddb421456ead986b95da8bc8ca80908e",
        UINT64_C(0x2136b40),
        UINT64_C(0x22828bc),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Explicit climate fields before validation. The OnGUI prologue keeps the
     * `stp x30, x21, [sp, #-32]!` pair shape, so the trampoline contract and
     * the planted x21 slot are unchanged; only the VMAs move. */
    {
        "67b423acdd1bcd8f557bf580a21c1d1f29bc2e3f",
        UINT64_C(0x2136b94),
        UINT64_C(0x2282910),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Condition climate passed to validation. The OnGUI prologue keeps the
     * `stp x30, x21, [sp, #-32]!` pair shape, so the trampoline contract and
     * the planted x21 slot are unchanged; only the VMAs move. */
    {
        "bdf1f16dc7616a2ae47a0643cf9ffc326822dce6",
        UINT64_C(0x2136cb0),
        UINT64_C(0x2282a2c),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Live material name and climate diagnostics. The OnGUI prologue keeps the
     * `stp x30, x21, [sp, #-32]!` pair shape, so the trampoline contract and
     * the planted x21 slot are unchanged; only the VMAs move. */
    {
        "0056bc0cce24eda1593a564b8787c0e961d4b9e4",
        UINT64_C(0x2136e88),
        UINT64_C(0x2282c04),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Tiny-source classification and failure reporting. The OnGUI prologue keeps the
     * `stp x30, x21, [sp, #-32]!` pair shape, so the trampoline contract and
     * the planted x21 slot are unchanged; only the VMAs move. */
    {
        "979d7e8dc25b25831c8fc2ab26cb0a2371a7ede8",
        UINT64_C(0x21375a0),
        UINT64_C(0x228331c),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* FAR string-pool memory reduction. The OnGUI prologue keeps the
     * `stp x30, x21, [sp, #-32]!` pair shape, so the trampoline contract and
     * the planted x21 slot are unchanged; only the VMAs move. */
    {
        "db2f0ef770b038426879bf4562da0466b85d4535",
        UINT64_C(0x21377ac),
        UINT64_C(0x2283528),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Lazy FAR mapping index and load timings. The OnGUI prologue keeps the
     * `stp x30, x21, [sp, #-32]!` pair shape, so the trampoline contract and
     * the planted x21 slot are unchanged; only the VMAs move. */
    {
        "915af8ba551fb67f73ed6acdb06ebcaba3dd1f10",
        UINT64_C(0x2139e7c),
        UINT64_C(0x2285bf8),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Buffered FAR index */
    {
        "f28c62c7a6e1764106581823c8465a339cbfd444",
        UINT64_C(0x213a524),
        UINT64_C(0x22862a0),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Buffered FAR index */
    {
        "e1676bf1e7965abc1658a2a20dc6120f038db63d",
        UINT64_C(0x2141544),
        UINT64_C(0x228d2c0),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Buffered FAR index */
    {
        "2f5447b0bf6e688178808f08413ce645b50fcda6",
        UINT64_C(0x21432f8),
        UINT64_C(0x228f074),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Buffered FAR index */
    {
        "16995e76c8cc09d4d72b2d9b4f9e18149b8aa69d",
        UINT64_C(0x214c538),
        UINT64_C(0x22982b4),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Buffered FAR index */
    {
        "702a5010fa93981e9b81ce88df5e70fd6961d300",
        UINT64_C(0x2156758),
        UINT64_C(0x22a24d4),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Buffered FAR index */
    {
        "873d8316866ff1ea0c573b8aa710789dcd68161d",
        UINT64_C(0x2156758),
        UINT64_C(0x22a24d4),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Buffered FAR index */
    {
        "10458cde8ed0ed30148a13629b79f4f584615f85",
        UINT64_C(0x21598d8),
        UINT64_C(0x22a5654),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Buffered FAR index */
    {
        "1efae0331ca8ef3e32352a365e79e24ffe97fb65",
        UINT64_C(0x215a2b0),
        UINT64_C(0x22a602c),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Buffered FAR index */
    {
        "e9d2483e17a0d038d482749c68f60b61cc6af2f4",
        UINT64_C(0x215c764),
        UINT64_C(0x22a84e0),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Buffered FAR index */
    {
        "2bf255b1e5c2b4047ad817c30cef4cae4235352b",
        UINT64_C(0x215d524),
        UINT64_C(0x22a92a0),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Buffered FAR index */
    {
        "0c8717338b8b03fad690561bf21f55d12b3935b5",
        UINT64_C(0x2163894),
        UINT64_C(0x22af610),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Buffered FAR index */
    {
        "702a53c3e1bf0f559c179e68bdd08720d1f31638",
        UINT64_C(0x2163b18),
        UINT64_C(0x22af894),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Buffered FAR index */
    {
        "18de66a9fa06f2cc35eb7142da6a60fe819c9390",
        UINT64_C(0x2163d60),
        UINT64_C(0x22afadc),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Buffered FAR index */
    {
        "e1ac920e8893b2247855cc2be09256c009df22d2",
        UINT64_C(0x2164134),
        UINT64_C(0x22afeb0),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Buffered FAR index */
    {
        "0a2669887f9e90a67fcdcd960ff9d12273320535",
        UINT64_C(0x2164490),
        UINT64_C(0x22b020c),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Buffered FAR index */
    {
        "f7d25348973b3ff8ad2da70846edae41c9e9ad02",
        UINT64_C(0x2164490),
        UINT64_C(0x22b020c),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Buffered FAR index */
    {
        "d975e198a2716262468834a2ca31b5a4202df0d0",
        UINT64_C(0x21647e0),
        UINT64_C(0x22b055c),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Buffered FAR index */
    {
        "401e1b0d6070e64ccc6291afd41a4c7038a06bf9",
        UINT64_C(0x21653fc),
        UINT64_C(0x22b1178),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Buffered FAR index */
    {
        "0ad3c0e205ae296c625d957c10c003140b97e1b2",
        UINT64_C(0x2165d00),
        UINT64_C(0x22b1a7c),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Buffered FAR index */
    {
        "701d41009796a03ac2198f7c801f6fbb62fb69b1",
        UINT64_C(0x215f3ec),
        UINT64_C(0x22ab168),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Buffered FAR index */
    {
        "ce75d4104a033780779f0d533d218bf0a1e61f6a",
        UINT64_C(0x215ff54),
        UINT64_C(0x22abcd0),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Buffered FAR index */
    {
        "949bd7fd071505926d5b2aad7454935ab3026064",
        UINT64_C(0x215ff80),
        UINT64_C(0x22abcfc),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Buffered FAR index */
    {
        "dfcd12eccb69e54708e986076b5e4799fd50ab7d",
        UINT64_C(0x215ff94),
        UINT64_C(0x22abd10),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Buffered FAR index */
    {
        "f8b9c1b32a416e0776a9cff6713d571f37f5e536",
        UINT64_C(0x215fd9c),
        UINT64_C(0x22abb18),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Buffered FAR index */
    {
        "5a6d38171ca137073913b353a7bf839d71a9600b",
        UINT64_C(0x215ffc4),
        UINT64_C(0x22abd40),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Buffered FAR index */
    {
        "d01796fd7845f1723297c3fb33e9292693c6c99f",
        UINT64_C(0x216786c),
        UINT64_C(0x22b35e8),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Buffered FAR index */
    {
        "065821a2d4a313917dc646422cf7c02881ec0c94",
        UINT64_C(0x21678c0),
        UINT64_C(0x22b363c),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Buffered FAR index */
    {
        "e6eaa0d9557a8cb06bf966793c191358ee092172",
        UINT64_C(0x2161aa8),
        UINT64_C(0x22ad824),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* RDB array feasibility strict probe */
    {
        "d6e2fd51ac11a03c7114a5ba76d7362ded9b343b",
        UINT64_C(0x2161ee8),
        UINT64_C(0x22adc64),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Runtime RDB array pages */
    {
        "bb67511a2f17a6dfe2e714a39df6deb02c6944d0",
        UINT64_C(0x217794c),
        UINT64_C(0x22c36c8),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Dungeon render census */
    {
        "5cd329f7375861c6f84b4fdd9b974b2756ace9a5",
        UINT64_C(0x2178bb0),
        UINT64_C(0x22c492c),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Offscreen enemy visual skip */
    {
        "790010f81e6e2ec2fc7b8900af5a2e8ec44dc632",
        UINT64_C(0x2179318),
        UINT64_C(0x22c5094),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Dungeon-wide padded array page */
    {
        "37481e1b84e9e59b0f5a09e23e92e53cebab1cc6",
        UINT64_C(0x21794f8),
        UINT64_C(0x22c5274),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Owner slot census */
    {
        "10a440046be8ae26c6942da073da745e7cf569ce",
        UINT64_C(0x2179adc),
        UINT64_C(0x22c5858),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* RMB-only menu array generator */
    {
        "c22a318426576fa1499a380181cbd7c4d7a01dca",
        UINT64_C(0x2179348),
        UINT64_C(0x22c50c4),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Purge obsolete RDB array records */
    {
        "0fa12f24683fd2fd4c56452bb7ce44d8925ac784",
        UINT64_C(0x21799bc),
        UINT64_C(0x22c5738),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Dungeon load timeline */
    {
        "d663e8ad84820c5359a819f51cc60fee0a832adf",
        UINT64_C(0x217b26c),
        UINT64_C(0x22c6fe8),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Dungeon load stage markers */
    {
        "2ebbafbb856b21ea35d60e3c210e91b9959cb086",
        UINT64_C(0x217b738),
        UINT64_C(0x22c7a88),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Monotonic load stage clock */
    {
        "439cb65fa98e6dce490ab4e04d14a7eef86ed05c",
        UINT64_C(0x217b9b8),
        UINT64_C(0x22c7d08),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Defer memory trims during dungeon load */
    {
        "5148ee59e6cd6c36d018f391b02e49742385c773",
        UINT64_C(0x217bb58),
        UINT64_C(0x22c7ea8),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Dungeon layout stage timers */
    {
        "57c8f363193a97bb2c3c75ab32f736fdba916a7f",
        UINT64_C(0x217c07c),
        UINT64_C(0x22c83cc),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Placement and quest stage timers */
    {
        "526a7f6586eac98b392af770841918f825b79c15",
        UINT64_C(0x217c0a4),
        UINT64_C(0x22c869c),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Enable and automap stage timers */
    {
        "8f379b1f01b92e88d845c106b3fdfa8afb5b4a96",
        UINT64_C(0x217c214),
        UINT64_C(0x22c8bd4),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Strip profiling diagnostics from release */
    {
        "0528db449fe6d11984d987876ac60751dabea811",
        UINT64_C(0x2175f04),
        UINT64_C(0x22c1c80),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Dungeon loading overlay */
    {
        "a22b8d9ad35ccf8eba782a652c096ecc62aa093f",
        UINT64_C(0x2177c74),
        UINT64_C(0x22c3ca0),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Loading overlay text only */
    {
        "edf5a1ee0411dd266879fe44347c1ae0dfa3f0dc",
        UINT64_C(0x2177af0),
        UINT64_C(0x22c3b1c),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Reuse FAR across texture block changes */
    {
        "5fd54447976dff3c0b2bc8b56e8688b26b171e37",
        UINT64_C(0x2178210),
        UINT64_C(0x22c423c),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Stock menu scene and FAR variant reuse */
    {
        "49fcf06349610374ef6ccd3017dd2b54e7459b2d",
        UINT64_C(0x2178150),
        UINT64_C(0x22c417c),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Owner console history bridge */
    {
        "392470c90a4cef7aaf125129c0e60d86b4b38aed",
        UINT64_C(0x21782a0),
        UINT64_C(0x22c455c),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Texture generation cleanup and job page */
    {
        "db79af4dbcf43056d367929b9bde7c59139f2fee",
        UINT64_C(0x21785a8),
        UINT64_C(0x22c4864),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Parallel ASTC texture cook and pause handling */
    {
        "beabd43ba7bc1dba67a3b2b6744139892017907f",
        UINT64_C(0x2183408),
        UINT64_C(0x22cf6c4),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Array variant parse and texture plan resume */
    {
        "49b3f3b955dae1b46168f4018fdd0b40d8ace8b8",
        UINT64_C(0x2183a78),
        UINT64_C(0x22cfd34),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* FAR journal and stage header */
    {
        "4fc0059ba5288c5e47585e4458558b74c7b708d6",
        UINT64_C(0x2183fc8),
        UINT64_C(0x22d0284),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* FAR build pacing and trim deferral */
    {
        "c8fb90c424ab4d759b4d89f5ce919d8b10538b23",
        UINT64_C(0x21842c4),
        UINT64_C(0x22d0580),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Buffered FAR index */
    {
        "b40300842e34b999841628e8f2f70c4dc7761eee",
        UINT64_C(0x21887a8),
        UINT64_C(0x22d4a64),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Buffered FAR index */
    {
        "0779eef81398ca64b452efe81a37e8bac1bf8d07",
        UINT64_C(0x2189f88),
        UINT64_C(0x22d6244),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Buffered FAR index */
    {
        "58d9eb16ef36a6384a3df4b4625ebb4945e868fd",
        UINT64_C(0x218c35c),
        UINT64_C(0x22d8618),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Buffered FAR index */
    {
        "1b01af3f04b05b8b75c395633a4a473ab51b5d13",
        UINT64_C(0x218e490),
        UINT64_C(0x22da74c),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Buffered FAR index */
    {
        "c7b1e55b7f6a401966d17c6592b6b92e416065aa",
        UINT64_C(0x218e90c),
        UINT64_C(0x22dabc8),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Buffered FAR index */
    {
        "a0ea5aa74038834432ec690b14aaefcad5ac2997",
        UINT64_C(0x218e928),
        UINT64_C(0x22dabe4),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Buffered FAR index */
    {
        "47370437a2c23750e7c912cfcfb8af66beba57b8",
        UINT64_C(0x218ea80),
        UINT64_C(0x22dad3c),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Buffered FAR index */
    {
        "96044e1609f6738cc8bcf7f77dc11b27b947bd24",
        UINT64_C(0x218e720),
        UINT64_C(0x22da9dc),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Buffered FAR index */
    {
        "b0490048b47a228cd7381c7a549feec58e68f874",
        UINT64_C(0x218fe84),
        UINT64_C(0x22dc140),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Buffered FAR index */
    {
        "5db2985c86cdb6f35c303b10e70ec13398b210d5",
        UINT64_C(0x21932f4),
        UINT64_C(0x22df5b0),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Buffered FAR index */
    {
        "7c53577a374d286933039fe26fde910d9f574c49",
        UINT64_C(0x2195bd0),
        UINT64_C(0x22e1fc8),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Buffered FAR index */
    {
        "ae710559ed28c51dadfaa198e84fea323fd80efd",
        UINT64_C(0x2196380),
        UINT64_C(0x22e2778),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Buffered FAR index */
    {
        "15c4772308167683c7e4c4c332cf7d03ef28e7b1",
        UINT64_C(0x2196368),
        UINT64_C(0x22e2864),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Buffered FAR index */
    {
        "cfddc11cbc2386948d273fb258349779e80e71cc",
        UINT64_C(0x2196cdc),
        UINT64_C(0x22e31d8),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Buffered FAR index */
    {
        "066babc8b0dac5fd68bc13f8634bc07e033c0221",
        UINT64_C(0x219875c),
        UINT64_C(0x22e4c58),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Buffered FAR index */
    {
        "d73ff88632b9b64f486cfba2ac6b3235195c913b",
        UINT64_C(0x2198bc4),
        UINT64_C(0x22e50c0),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Buffered FAR index */
    {
        "291e18d8b119ef9d9f600052aa61f69753f977df",
        UINT64_C(0x21996c8),
        UINT64_C(0x22e5bc4),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Buffered FAR index */
    {
        "f8bc84846e93c6fd59e5539377f66142f5893d77",
        UINT64_C(0x2199ffc),
        UINT64_C(0x22e671c),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Buffered FAR index */
    {
        "e1e4b2cfaaeb35627b53c9792f4914016e7afa15",
        UINT64_C(0x2199fe0),
        UINT64_C(0x22e6700),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Buffered FAR index */
    {
        "0c286e522ee1cc4d406d1b7c09f333b29b83561c",
        UINT64_C(0x219a038),
        UINT64_C(0x22e6758),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Buffered FAR index */
    {
        "0cd496edd45c635cd90a8f5aa37047b42a140f1f",
        UINT64_C(0x219aa18),
        UINT64_C(0x22e7a78),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Buffered FAR index */
    {
        "3d8a99eeb2d469a951c3a0f0d165829117af81a1",
        UINT64_C(0x219b1f8),
        UINT64_C(0x22e8258),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Buffered FAR index */
    {
        "167ce57cfe5dd8c609e0f087e40baa124682d847",
        UINT64_C(0x219b604),
        UINT64_C(0x22e8664),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Buffered FAR index */
    {
        "07dcbad87404d2b1fbf25308c3d61f1198685420",
        UINT64_C(0x219b858),
        UINT64_C(0x22e88d8),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Buffered FAR index */
    {
        "2361fd6cb6e2a666bee87fbcff42f922733fcf75",
        UINT64_C(0x219c4a4),
        UINT64_C(0x22e9924),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Buffered FAR index */
    {
        "4ef0b69d6da3df815fea4f87b3696efe384f96a1",
        UINT64_C(0x219c53c),
        UINT64_C(0x22e9c74),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Buffered FAR index */
    {
        "05ac58c39eca5e8df7e0c8012f28262fcbe8cfb8",
        UINT64_C(0x219c53c),
        UINT64_C(0x22e9c84),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Buffered FAR index */
    {
        "f91f678bc34a1fcad2089e6dd235ed1229606ee4",
        UINT64_C(0x219c53c),
        UINT64_C(0x22e9cb4),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Buffered FAR index */
    {
        "dde9799ad26144a880f4bc7f0a8e5df960ac6444",
        UINT64_C(0x219c5ec),
        UINT64_C(0x22e9d64),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Buffered FAR index */
    {
        "bbb8fb3023aa1acc49491b5967fa02086b823bdf",
        UINT64_C(0x219d320),
        UINT64_C(0x22eaa98),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Buffered FAR index */
    {
        "55ac1a7a871c59aa2b8b14ae8826d9f3c3035558",
        UINT64_C(0x219ff24),
        UINT64_C(0x22ed69c),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Buffered FAR index */
    {
        "2c8da6b83314a34abc839719010bb97afb7f2b48",
        UINT64_C(0x21a16ec),
        UINT64_C(0x22eee64),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Buffered FAR index */
    {
        "bdc4e13d08bbf463487fbe0ae75d574e7ff327ca",
        UINT64_C(0x21a37d4),
        UINT64_C(0x22f0f4c),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Buffered FAR index */
    {
        "45bd6456a7e870870402bb9ee4d2998f50e9fa6c",
        UINT64_C(0x21a42f8),
        UINT64_C(0x22f1a70),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Buffered FAR index */
    {
        "2dd81cb9e5b84722a2291cee9274cd2fe6a5a186",
        UINT64_C(0x21a4d8c),
        UINT64_C(0x22f2504),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Buffered FAR index */
    {
        "a651a1a37aed59bc3fb149480bdf06d7f95cc7d5",
        UINT64_C(0x21a4f04),
        UINT64_C(0x22f267c),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Buffered FAR index */
    {
        "8d519ca4e3983534ac1fc4005ad86897f2b60ba1",
        UINT64_C(0x21a545c),
        UINT64_C(0x22f2bd4),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Buffered FAR index */
    {
        "c4d915c103b319496b48410740b150dca9a6556a",
        UINT64_C(0x21a7440),
        UINT64_C(0x22f4cf8),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Buffered FAR index */
    {
        "024ead7a31b07d972834a81fc29d5f2198fe9079",
        UINT64_C(0x21a7468),
        UINT64_C(0x22f4d50),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Buffered FAR index */
    {
        "b3d5ca9152ae8963bb1ddb083e268b1ed0f759df",
        UINT64_C(0x21a7940),
        UINT64_C(0x22f5228),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* FAR start distance slider (70-250 m, 10 m steps, apply on release). */
    {
        "6f79e759e8aa5cacc17323fca04f9f8a7c8a04b3",
        UINT64_C(0x21fef5c),
        UINT64_C(0x234e8e8),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* FAR slider kept; Select+Start gameplay chord removed (exit gesture conflict). */
    {
        "517ff1753a91ddfc9f4b5236349bb8948b31e226",
        UINT64_C(0x21fee38),
        UINT64_C(0x234e7c4),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Material cache pruned by age instead of cleared on a live world. */
    {
        "a713f336f26b438556da13666760946c6832b88f",
        UINT64_C(0x21feee8),
        UINT64_C(0x234e874),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Wave-1 audit fixes: material prune units, census probe latch, ASTC blob cache, FAR proxy release, menu rows, settings guard. */
    {
        "53ef89b0526e6830bd5126e67b38b137eaf79f1a",
        UINT64_C(0x21fef5c),
        UINT64_C(0x234e8e8),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Wave-2 audit fixes: RDB page key and zero-owner sweep, trim mutual exclusion, RAM-scaled comfortable floor, JNI region exceptions and type hierarchy. */
    {
        "4243e47e7a975583c05e1ac2649e60c080eb20d3",
        UINT64_C(0x21ffe68),
        UINT64_C(0x234f7f4),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Wave-3 audit fixes: FAR boundary updated in place, rejected tier registrations retried, JNI critical slots and NPE. */
    {
        "a37e2c6d61824e9dee9025e841baf24dc7c42a58",
        UINT64_C(0x22001d8),
        UINT64_C(0x234fb64),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    {
        "f201a6f6342f05298be54bfc1603fb730e4ba42f",
        UINT64_C(0x2200914),
        UINT64_C(0x23502a0),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_runtime_v2_compact_device_generated,
    },
    {
        "83a2043d8950931b86d0887416ed3a40664f5f7d",
        UINT64_C(0x22018fc),
        UINT64_C(0x2351288),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_runtime_v2_compact_device_generated,
    },
    {
        "7c13ed70b3c917d59487d4babc56bb9fb1690535",
        UINT64_C(0x220193c),
        UINT64_C(0x23512c8),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_runtime_v2_compact_device_generated,
    },
    {
        "8242ac051daa2bcd6c0c2d28694b9f4f946b251c",
        UINT64_C(0x2201c40),
        UINT64_C(0x23515cc),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_runtime_v2_compact_device_generated,
    },
    {
        "bb70e27d3016b1ebce05d292300e4ed15a0ddec2",
        UINT64_C(0x22022e0),
        UINT64_C(0x2351c6c),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_runtime_v2_compact_device_generated,
    },
    {
        "d3398fa1487085c1cc49ed7516ffec1bdb585bc6",
        UINT64_C(0x2203bc4),
        UINT64_C(0x2353550),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_runtime_v2_compact_device_generated,
    },
    {
        "b9b43f07a00e7e3d72cff68b7995057ff2cbc376",
        UINT64_C(0x2203f90),
        UINT64_C(0x235391c),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_runtime_v2_compact_device_generated,
    },
    {
        "6b631a15a9ca5f8819af61813ae4daa6795b986f",
        UINT64_C(0x2204370),
        UINT64_C(0x2353cfc),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_runtime_v2_compact_device_generated,
    },
    {
        "67016b745e52119dcff2befa94baec167309c3a1",
        UINT64_C(0x22043bc),
        UINT64_C(0x2353d48),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_runtime_v2_compact_device_generated,
    },
    {
        "8ee05e4c501f2c7d99c83de4de59f1e913e3d726",
        UINT64_C(0x220549c),
        UINT64_C(0x2354e28),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_runtime_v2_compact_device_generated,
    },
    {
        "c2550da9dbab190e68390891d985f1bafdf996a6",
        UINT64_C(0x220550c),
        UINT64_C(0x2354e98),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_runtime_v2_compact_device_generated,
    },
    {
        "45a52a18ba150b300e1d6e1e34ec6c980647ffab",
        UINT64_C(0x220560c),
        UINT64_C(0x2355404),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_runtime_v2_compact_device_generated,
    },
    {
        "ada93a52eb7f8534678e172d097c65a2a1d5a362",
        UINT64_C(0x2205654),
        UINT64_C(0x235544c),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_runtime_v2_compact_device_generated,
    },
    {
        "2f5f74aec11c060e06cf6a0355af1b2159f06be3",
        UINT64_C(0x22061dc),
        UINT64_C(0x2356ee8),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_runtime_v2_compact_device_generated,
    },
    {
        "d60a4f552ce5f881e8f9f3b4a4ee9c1f55fc3757",
        UINT64_C(0x22062e4),
        UINT64_C(0x23571a0),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_runtime_v2_compact_device_generated,
    },
    {
        "be1085401391c88b48455feca8d9a7ebaa4a6a43",
        UINT64_C(0x22063b4),
        UINT64_C(0x23573c8),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_runtime_v2_compact_device_generated,
    },
    {
        "b5ce0256bc468b4aa545bac11a82e4dbddb3f90d",
        UINT64_C(0x22063b4),
        UINT64_C(0x2357440),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_runtime_v2_compact_device_generated,
    },
    {
        "bf40b492fd9dd9fff57f06c79289fb8bd7d6e0a4",
        UINT64_C(0x22063b4),
        UINT64_C(0x2357440),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_runtime_v2_compact_device_generated,
    },
    {
        "efb4d6ec422c786e09f27c4703562c7c2b35a955",
        UINT64_C(0x22065ec),
        UINT64_C(0x2357678),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_runtime_v2_compact_device_generated,
    },
    {
        "979835adaa069ea562697a60ddf714265b8aeb24",
        UINT64_C(0x220652c),
        UINT64_C(0x23575b8),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_runtime_v2_compact_device_generated,
    },
    /* UI323 managed fixes (menu governor guard, FAR identity). */
    {
        "0c8257c3e5587a6d00110a5dc7ff7571fba7c794",
        UINT64_C(0x2206804),
        UINT64_C(0x2357890),
        snap_owner_on_gui_guard_ui323_20261130,
        snap_owner_listbox_draw_guard_ui323_20261130,
    },
    {
        "849210cb2b4eb3fe7d22c8a17f6db2445fc91423",
        UINT64_C(0x220681c),
        UINT64_C(0x23578a8),
        snap_owner_on_gui_guard_ui324_20261130,
        snap_owner_listbox_draw_guard_ui324_20261130,
    },
    {
        "636f4ea25a5c96b7053abd4ca4460cce72434960",
        UINT64_C(0x2206840),
        UINT64_C(0x23578cc),
        snap_owner_on_gui_guard_ui325_20261130,
        snap_owner_listbox_draw_guard_ui325_20261130,
    },
    {
        "0619f77845093b39dc1321ee1c450ccdba0d314a",
        UINT64_C(0x2206858),
        UINT64_C(0x23578e4),
        snap_owner_on_gui_guard_ui326_20261130,
        snap_owner_listbox_draw_guard_ui326_20261130,
    },
    /* UI327: OSK/OSD resolution scaling, console and character-creation
     * text, new-game first dungeon exit wait. */
    {
        "d265b24134fcc7db8d4df25f11ead7b901475758",
        UINT64_C(0x2206b18),
        UINT64_C(0x2357e94),
        snap_owner_on_gui_guard_ui326_20261130,
        snap_owner_listbox_draw_guard_ui326_20261130,
    },
    /* Character creation text and D-pad answers: class questions, biography, reflex. */
    {
        "f5c95f52d4d1734ed2fef2f960befeb489ccc6df",
        UINT64_C(0x2206c50),
        UINT64_C(0x2358510),
        snap_owner_on_gui_guard_ui326_20261130,
        snap_owner_listbox_draw_guard_ui326_20261130,
    },
    /* Further UI text increases: biography, reflex, character sheet, spellbook. */
    {
        "85f7bc398b48afe8f4bdb639a974de76a761bd2b",
        UINT64_C(0x2206cc0),
        UINT64_C(0x2358844),
        snap_owner_on_gui_guard_ui326_20261130,
        snap_owner_listbox_draw_guard_ui326_20261130,
    },
    /* Class questions parchment raised and text reflowed to full width. */
    {
        "25def9b54866e914610e130b23f63261dfd8a81d",
        UINT64_C(0x2206da0),
        UINT64_C(0x2359260),
        snap_owner_on_gui_guard_ui326_20261130,
        snap_owner_listbox_draw_guard_ui326_20261130,
    },
    /* Class questions parchment extended into the 4:3 bottom letterbox and cursor policy. */
    {
        "b854b1c4e41304bb3ece617e1550fc00875f2653",
        UINT64_C(0x2206da0),
        UINT64_C(0x2359304),
        snap_owner_on_gui_guard_ui326_20261130,
        snap_owner_listbox_draw_guard_ui326_20261130,
    },
    /* Class questions animation watchdog, fixed answer indices and active-animation guard. */
    {
        "3d02a5278e35afd670104168a53b82ae933dbb8d",
        UINT64_C(0x2206e50),
        UINT64_C(0x2359780),
        snap_owner_on_gui_guard_ui326_20261130,
        snap_owner_listbox_draw_guard_ui326_20261130,
    },
    /* Final class description OK and scroll-state reset; class question watchdog retained. */
    {
        "8218ac35dca1c0b825653f9291b3665ab4a73154",
        UINT64_C(0x2206e48),
        UINT64_C(0x2359794),
        snap_owner_on_gui_guard_ui326_20261130,
        snap_owner_listbox_draw_guard_ui326_20261130,
    },
    /* Right-stick A key route, final Yes/No and RevealAnswer scroll. */
    {
        "1bd111d463000ae3635b7ed9b4fda472105d0cdf",
        UINT64_C(0x2206e70),
        UINT64_C(0x2359880),
        snap_owner_on_gui_guard_ui326_20261130,
        snap_owner_listbox_draw_guard_ui326_20261130,
    },
    /* Uniform RDB Array page budget, clamp and latched stock fallback.
     * OnGUI keeps the stp x30,x21,[sp,#-32]! prologue; ListBox.Draw keeps
     * the 6dbb23e9 entry. */
    {
        "79b348512266493fbc56c59311593c18036eb4eb",
        UINT64_C(0x2207a44),
        UINT64_C(0x235a454),
        snap_owner_on_gui_guard_ui326_20261130,
        snap_owner_listbox_draw_guard_ui326_20261130,
    },
    /* Travel-map header label scale on the same page budget. */
    {
        "c437d2b942f09916cc9bf68552e0a5f94ebed4c2",
        UINT64_C(0x2207b1c),
        UINT64_C(0x235a6d4),
        snap_owner_on_gui_guard_ui326_20261130,
        snap_owner_listbox_draw_guard_ui326_20261130,
    },
    /* Final UI font pass. */
    {
        "08a694ec6077c3d01e97c5b81a20ab2ff1d258ca",
        UINT64_C(0x2207c5c),
        UINT64_C(0x235adcc),
        snap_owner_on_gui_guard_ui326_20261130,
        snap_owner_listbox_draw_guard_ui326_20261130,
    },
    /* Native LargeFont pass and automap nameplate multiplier. */
    {
        "2091b457beec453abcad5b7db21f2919a0995185",
        UINT64_C(0x2207d04),
        UINT64_C(0x235b0d8),
        snap_owner_on_gui_guard_ui326_20261130,
        snap_owner_listbox_draw_guard_ui326_20261130,
    },
    /* Context button hints pass. */
    {
        "4c7f43db104af97a4cc866cc2e247caf5aa02c5b",
        UINT64_C(0x220d4f8),
        UINT64_C(0x2364ae8),
        snap_owner_on_gui_guard_ui326_20261130,
        snap_owner_listbox_draw_guard_ui326_20261130,
    },
    /* Wizard navigation and larger-hint pass. */
    {
        "20abf3e8a1d9b8a86db3a09489ff479da1d5a723",
        UINT64_C(0x220d350),
        UINT64_C(0x2364ab8),
        snap_owner_on_gui_guard_ui326_20261130,
        snap_owner_listbox_draw_guard_ui326_20261130,
    },
    /* Start-as-Play, hint-free wizard/Advanced, focus wash, L1/R1 tabs. */
    {
        "188021addc3510639433572f8dd5679dce4303e2",
        UINT64_C(0x220d3a8),
        UINT64_C(0x2364f24),
        snap_owner_on_gui_guard_ui326_20261130,
        snap_owner_listbox_draw_guard_ui326_20261130,
    },
    /* Hint text corrections and wizard/Advanced wash removal. */
    {
        "bc2724740ac5c569353647fc0e8a17fe58f813be",
        UINT64_C(0x220d3c8),
        UINT64_C(0x2364eec),
        snap_owner_on_gui_guard_ui326_20261130,
        snap_owner_listbox_draw_guard_ui326_20261130,
    },
    /* Select-toggle hints where the bar has no room on wide screens. */
    {
        "e93e410071380b54fc50b84c71f22c026b8a69e6",
        UINT64_C(0x220d574),
        UINT64_C(0x2365334),
        snap_owner_on_gui_guard_ui326_20261130,
        snap_owner_listbox_draw_guard_ui326_20261130,
    },
    /* Buffered FAR index */
    {
        "56e382edf369c08025cef0db6e4d5379301bb795",
        UINT64_C(0x21a7940),
        UINT64_C(0x22f5290),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Buffered FAR index */
    {
        "dca4668737f646eeae0f22d5cda983e7d54f06fc",
        UINT64_C(0x21a79f8),
        UINT64_C(0x22f4c48),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Buffered FAR index */
    {
        "aabbe17386acfa5a90ed69305cb76d938c888bbb",
        UINT64_C(0x21a5910),
        UINT64_C(0x22f2b60),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Buffered FAR index */
    {
        "f062deb8e3076fca9154d5e3a1cfa8d1a0b33d19",
        UINT64_C(0x21a6084),
        UINT64_C(0x22f32d4),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Buffered FAR index */
    {
        "0572c09ab3d93fbc4c451c3f3ba5aab91a736cfa",
        UINT64_C(0x21a6588),
        UINT64_C(0x22f37d8),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Buffered FAR index */
    {
        "87732caff4539369e2674cc2e0a9064440165533",
        UINT64_C(0x21a75bc),
        UINT64_C(0x22f480c),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Buffered FAR index */
    {
        "a099d1ba11ad4ba7e7b9862752c48a861952c59c",
        UINT64_C(0x21a7818),
        UINT64_C(0x22f4a68),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* City-light evaluation cap diagnostic */
    {
        "c51b9ebb07b96a9c42dae85b6d6f8177abbd2492",
        UINT64_C(0x21a5d2c),
        UINT64_C(0x22f2f7c),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Session automation and shader vertex census */
    {
        "6ca37148b64c1de3c3d9e647d23b2ed71677c4f2",
        UINT64_C(0x21a7f50),
        UINT64_C(0x22f51a0),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Stable session automation */
    {
        "6f31eb4777e1905e28f8c5677a4c4528487bd9eb",
        UINT64_C(0x21a7e2c),
        UINT64_C(0x22f507c),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Live city-light diagnostic switches */
    {
        "f6ac8a7f7372ceffa7cf75bf0bf99bb007421f27",
        UINT64_C(0x21a94c8),
        UINT64_C(0x22f6718),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Baked city light for billboards and combined models */
    {
        "4ecc1eb0de095f4fb023397d614cd3d612837113",
        UINT64_C(0x21aba18),
        UINT64_C(0x22f8c68),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Settled lamp set bake */
    {
        "6045b3a77184519578af5222d390dff32572e58b",
        UINT64_C(0x21aba48),
        UINT64_C(0x22f8c98),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* One-shot city light bake */
    {
        "99dcee0937255e65fb3822d7a82c1b11c0cbb0f8",
        UINT64_C(0x21aba10),
        UINT64_C(0x22f8c60),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Save-load and menu memory counters */
    {
        "a2f7b78e9f655de906ccc4683e1cacd3f2a12517",
        UINT64_C(0x21a8e68),
        UINT64_C(0x22f60b8),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Mesh-cache eviction under pressure and after save load */
    {
        "fee3050a3ae3297cf2f5b6275a7a578218f2cab9",
        UINT64_C(0x21ae400),
        UINT64_C(0x22fb650),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Mesh-cache eviction on load, transitions and pressure */
    {
        "765c4f013f5b21bc87a36bbc1192c15bfde86a29",
        UINT64_C(0x21ae45c),
        UINT64_C(0x22fb6ac),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Covered mesh-cache eviction and adaptive pressure prune */
    {
        "8fe19f3cc5f6bbaf91b47c8160dc18d61f0bde2d",
        UINT64_C(0x21aea44),
        UINT64_C(0x22fbc94),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Shed-before-load and Unity low-memory delivery */
    {
        "ca03137f4b8b17a1b24f1ed894c4201b041d7c2e",
        UINT64_C(0x21afda4),
        UINT64_C(0x22fcff4),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Dungeon-exit shed order: free, rebuild, then place player */
    {
        "47bb07b8802b5a3399ffc12e6bb5e054dfbf6b74",
        UINT64_C(0x21afdcc),
        UINT64_C(0x22fd2d0),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Frozen-player dungeon exit: mark, freeze, rebuild, reposition, unfreeze */
    {
        "2e7495830a1aa192c16838cc2af2728dde277566",
        UINT64_C(0x21aff1c),
        UINT64_C(0x22fdb58),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Save-load shed clears the material cache before the new world */
    {
        "5ef98f0d30d194ec614449a5c324f5ce0863f413",
        UINT64_C(0x21b002c),
        UINT64_C(0x22fd27c),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Bounded new-object attribution between census samples */
    {
        "d622525826f64ed16cdc772d371c34b64fd24008",
        UINT64_C(0x21b1000),
        UINT64_C(0x22fe250),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Drop the FAR material-facts cache in covered drains */
    {
        "54469074d841fb4cc920b0959751442455e3d853",
        UINT64_C(0x21b11bc),
        UINT64_C(0x22fe40c),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* One-shot attribution: reference holders, aggregates, drain accounting */
    {
        "618d61cea1f7911e50ae2f61f146e1b02433c897",
        UINT64_C(0x21b4118),
        UINT64_C(0x2301368),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Name the objects that survive a covered drain */
    {
        "7767e98677e14876cd20d6251c6498308a6fbc1a",
        UINT64_C(0x21b53c0),
        UINT64_C(0x2302610),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* World-scope release registry and double unload */
    {
        "023fe699c639414b85ba78bb9dc55c911d6645f0",
        UINT64_C(0x21b69ec),
        UINT64_C(0x2303c3c),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Transition mesh threshold and texture material-owner probe */
    {
        "b5e3a96a88c08708f5b75c4b22eedcdec36765ea",
        UINT64_C(0x21b6e48),
        UINT64_C(0x2304098),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Destroy orphaned world materials at covered transitions */
    {
        "9aa8398e4306c70e557058c6821e4e3c2c290359",
        UINT64_C(0x21b7824),
        UINT64_C(0x2304a74),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Revert orphan-material destruction (UI materials are not canvas-backed) */
    {
        "3debf00ee01f9e028bbd44aa733b15c9de827f5a",
        UINT64_C(0x21b77b4),
        UINT64_C(0x2304a04),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Share white UI solid textures and destroy the save screenshot on clear */
    {
        "30a22f34cd9157e53514553755e30c6b020e98c4",
        UINT64_C(0x21b7984),
        UINT64_C(0x2304c28),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Release the save screenshot when the save/load window is popped */
    {
        "31cda4ed091960d285e3cdf1a849eb25ba89fe16",
        UINT64_C(0x21b798c),
        UINT64_C(0x2304cd4),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Release level-mesh CPU copies in the common drain */
    {
        "eb71fdac9e02835c466060eae784e5a19e68b1d5",
        UINT64_C(0x21b7a9c),
        UINT64_C(0x2304de4),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Device text scale for list rows and message box popups */
    {
        "033c798e8bacb8cd346434f1786fd5616d94f69e",
        UINT64_C(0x21b7fc8),
        UINT64_C(0x23053e8),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Device text scale also applied to the yellow HUD popup text */
    {
        "aab0e66ecde860583e75db09ee7d2ca175620c34",
        UINT64_C(0x21b7fc8),
        UINT64_C(0x23053e8),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Device text scale and black shadow for the input message box prompt */
    {
        "2ea0db2c5eecb7d00ed502d833c0028303de52e3",
        UINT64_C(0x21b8038),
        UINT64_C(0x23054d4),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Clamp list rows in Update so ListBox.Draw stays byte-identical to the owner hook */
    {
        "98243a1587d7e39e033213a65e0071d641ff2c15",
        UINT64_C(0x21b8038),
        UINT64_C(0x230558c),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Per-area text scales: journal, talk prompt; backdrop for the input message box */
    {
        "fb6e6fee1483063da6d06f78a982c0633085eae1",
        UINT64_C(0x21b8258),
        UINT64_C(0x23059c4),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Talk prompt uses LargeFont; journal and input box text retained */
    {
        "97a0b2be11254301ba6a624398857b2ddefadc22",
        UINT64_C(0x21b8258),
        UINT64_C(0x23059c4),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Talk prompt reverted to stock; journal and input box scaling retained */
    {
        "5d5c8975435ce64579c599e373de3f29e7b3fc71",
        UINT64_C(0x21b8238),
        UINT64_C(0x23059a4),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Talk window: restore topic selection on return, B steps back, prompt scale; HUD popup factor */
    {
        "74622c20c84d43b9ebb35385966d1c730e25b814",
        UINT64_C(0x21b8310),
        UINT64_C(0x2305a7c),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Right stick scrolls journal pages and the dialogue history panel */
    {
        "c9583047a3c79fc02451c9f3e715c252845e0eb6",
        UINT64_C(0x21b8d94),
        UINT64_C(0x2306548),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Right stick scroll; talk B steps back on the hotkey path, return scroll, LargeFont; HUD mid-screen text */
    {
        "99a05b457b991a471c5079b8c5874164ffb0577f",
        UINT64_C(0x21b8d94),
        UINT64_C(0x23065b4),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Talk window diagnostics for prompt label and topic navigation */
    {
        "6c2c6f006a9077e92e457f17230c3910884cee61",
        UINT64_C(0x21b9094),
        UINT64_C(0x2306980),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Talk prompt MaxWidth fixed at 124; CancelWindow steps back one list level */
    {
        "fe1dde8db0eb55a790707563d532bb7421c36a9d",
        UINT64_C(0x21b90ec),
        UINT64_C(0x23069d8),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Talk window: returning with B keeps the parent group index for selection and scroll */
    {
        "cafcb045e276077ddd6c7c107c183fd4d51c3975",
        UINT64_C(0x21b90ec),
        UINT64_C(0x23069d8),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* ui_snap follows the owner's SelectedIndex after a list rebuild; talk restore logs the result */
    {
        "1d77fbddd2711918d1477ad6543505de51410bd7",
        UINT64_C(0x21b9104),
        UINT64_C(0x23069f0),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Talk topic list: bounded selection/hover/scroll state log; ui_snap adoption retained */
    {
        "8006d5ee10d01b8dcf81bd8ae173c073e0f91a2c",
        UINT64_C(0x21b91b4),
        UINT64_C(0x2306aa8),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Dialogue topic sync keeps the owner's selected row and scroll instead of forcing the first row */
    {
        "610f1d63ebf7ecf25f691cc6977a9aed2404978d",
        UINT64_C(0x21b91a4),
        UINT64_C(0x2306a98),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Save list: A on a row loads that save in Load mode */
    {
        "9bcfe63db9db6e224ee91d7f7faa5ac9c1d7e2ff",
        UINT64_C(0x21b9214),
        UINT64_C(0x2306bf0),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Interior light isolation switches; save-load card waits for settled frames */
    {
        "ffbac021b6f3bfcfa1f0ad062c8911f81270b59d",
        UINT64_C(0x21b9370),
        UINT64_C(0x2306d4c),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Billboard isolation flag for dungeon FPS; loading card waits for 30 settled frames */
    {
        "f58ea524f1dcdf33b413cf6aa4e88d5ac0e2917e",
        UINT64_C(0x21b95a4),
        UINT64_C(0x2306f80),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Census frame counter; interior light rig kill switch acts on the rig itself */
    {
        "24fdafac09036a192d9472ca37d78b383f7b602a",
        UINT64_C(0x21b9b60),
        UINT64_C(0x2307618),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Draw-flip logger names the renderers behind a flapping draw count */
    {
        "33df1b9c549f1eaa65885e0e9ffc9e0796e08211",
        UINT64_C(0x21bb328),
        UINT64_C(0x2308de0),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Legacy culler: 10% hysteresis for billboards, enemies, doors, NPCs and loot */
    {
        "e8edff1398ce495b259df995b74007515300b53f",
        UINT64_C(0x21bb338),
        UINT64_C(0x2308df0),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Draw-flip logger names material/mesh; load card waits for 90 settled frames and an initialised world */
    {
        "5a628e887884c1cd1ac8bf640d4daf1df1bd4c21",
        UINT64_C(0x21bb754),
        UINT64_C(0x230920c),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Draw-flip logger counts forceRenderingOff as not drawn */
    {
        "9cea5c056c7a4777344a8d51f60d22d8cf159f3d",
        UINT64_C(0x21bb764),
        UINT64_C(0x230921c),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* RDB array owner stops re-applying after repeated ownership rejects; reject diagnostics */
    {
        "99180ec036d3cf480d7b9d41d21157528c18b680",
        UINT64_C(0x21bbc78),
        UINT64_C(0x2309730),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Billboard facing gate: a still camera no longer rewrites every billboard rotation */
    {
        "89d005e12c6e2d93b83cbf9ff3345ce50e055214",
        UINT64_C(0x21bc190),
        UINT64_C(0x2309c48),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Lab A/B scheduler with baseline/static-facing/billboards-off/array-off stages; draw-flip cause fields */
    {
        "44b9fae626ae6daa2689222f84bee13c38ceb0b8",
        UINT64_C(0x21bddc0),
        UINT64_C(0x230b878),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Lab frame counters (draw/batches/setPass/tris/verts) in the log; culler block events; runtime array re-apply retries */
    {
        "e944ae14bc037e1b45fa5481f3fa9cd753ade4dc",
        UINT64_C(0x21be284),
        UINT64_C(0x230bd3c),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Census reports visible draw groups so the dungeon draw budget can be attributed */
    {
        "bc66b6b073f5992a43ae6f840d5b54b2e4ec0af0",
        UINT64_C(0x21bebd8),
        UINT64_C(0x230c690),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Lab stages baseline/props-off/billboards-off; census groups visible renderers by parent and kind */
    {
        "af1f659ff3cf807b2a13edd31c272abfd564760e",
        UINT64_C(0x21bf12c),
        UINT64_C(0x230cbe4),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Merge dungeon static props into one mesh per material per block (DFU_PROP_MERGE) */
    {
        "f38d6c0cbafef78a18c48e84f4b9a1dbacd0e1cf",
        UINT64_C(0x21c2214),
        UINT64_C(0x230fccc),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Prop merge: merge props inside the Models/Action nodes, not the nodes themselves */
    {
        "cbf7e3107b0baafd62ffae80fdf770b75ce1806b",
        UINT64_C(0x21c2194),
        UINT64_C(0x230fc4c),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Prop merge by material: every submesh of every static prop joins its material batch */
    {
        "82345d19708b859767841ae73a48ca2412474dbb",
        UINT64_C(0x21c7980),
        UINT64_C(0x2315438),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Dungeon block dormancy applies continuously; the A/B phase no longer disables it when off */
    {
        "9c92ba5458a1400a0fab69cd3e7174984f787037",
        UINT64_C(0x21c7980),
        UINT64_C(0x2315438),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Dormant blocks also switch off their lights; light count was the limiter in light-heavy rooms */
    {
        "6554a42aa7cdb3c049b2353262aa9c6e4fb93fef",
        UINT64_C(0x21c7bec),
        UINT64_C(0x23156a4),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Dungeon flats batching: one mesh per material per block, rebuilt only while the camera turns */
    {
        "56b4abf6021cf4a763003ff4900eb90d095101b5",
        UINT64_C(0x21cb924),
        UINT64_C(0x23193dc),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Flats batch: review fixes, block-aware visibility, animated torches with per-quad phase */
    {
        "69154b842a2d6e7124f5755571f509255094fbcf",
        UINT64_C(0x21cbe44),
        UINT64_C(0x23198fc),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Flats batch mirrors the block's live presentation renderer so merged flats are actually drawn */
    {
        "011009c32c03df62fd7c15fcb3cbf5036871abbd",
        UINT64_C(0x21cc094),
        UINT64_C(0x2319b4c),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Flats batch mirrors the block's two presenters; action props beyond DFU_ACTION_DISTANCE stop drawing */
    {
        "da08b675c8993b4a87f3b544f0d82839318a68d9",
        UINT64_C(0x21cdbc4),
        UINT64_C(0x231b67c),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Per-second frame budget logger; action-prop distance hiding left off after it punched holes in walls */
    {
        "fcb024a56f71ea7ca7643c1501ea4807686f3445",
        UINT64_C(0x21ce778),
        UINT64_C(0x231c230),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Cull lockout: culled blocks keep their retry budget, deferred source restore, every owner notified on uncull */
    {
        "4b1c71696ee7790dff31f510a0b20fd9f566596c",
        UINT64_C(0x21ced98),
        UINT64_C(0x231c850),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Dungeon light flicker off by default (it was what made the draw count breathe); loading card minimum 8s -> 2s */
    {
        "659c8c720dcac53c53bfb2ee4b4a856c68c36b1d",
        UINT64_C(0x21cfc5c),
        UINT64_C(0x231d714),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Dungeon layout phase timing: base/doors/lights/flats/enemies/actions per block */
    {
        "4879c20e05cbe1575498b4bc1b6bc779479cc242",
        UINT64_C(0x21d53e8),
        UINT64_C(0x2322ea0),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Save window: one press activates the selected row, list accepts arrows, scroller follows the selection */
    {
        "6a43b64f05d7fae15b13ac6e3aed1f26cf398f7f",
        UINT64_C(0x21d5458),
        UINT64_C(0x2322f7c),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Save window controller fixes; dungeon light switch disables the handler that re-enables lights */
    {
        "675dfc5d1209edfec057154648ed405705acdd1d",
        UINT64_C(0x21d566c),
        UINT64_C(0x2323190),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Save-load trim drops the second collection pass when free memory is comfortable */
    {
        "89a92aee2d9e7e3af864fb19e994f757da764ce6",
        UINT64_C(0x21d574c),
        UINT64_C(0x2323270),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Save-load trim skipped when memory is comfortable and texture memory is below the reclaim threshold */
    {
        "eb6cb0a7aede6c6a0952db0d1fc8641d4937fb30",
        UINT64_C(0x21d5854),
        UINT64_C(0x2323378),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Skip native trim when nothing is reclaimable; keep the loading card up through the dungeon transition */
    {
        "12648896d478c84078df109c4d5045981df86925",
        UINT64_C(0x21d59f4),
        UINT64_C(0x2323518),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Loading card holds from save completion so it does not drop at Game Loaded and reappear */
    {
        "18445120bdabf27a7916f75e77b2e0a1c87c8824",
        UINT64_C(0x21d5a28),
        UINT64_C(0x232354c),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Loading card logs the exact condition that hid it */
    {
        "142a0b9c593e4715623f6db4ad108ac836309413",
        UINT64_C(0x21d5e7c),
        UINT64_C(0x23239a0),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Loading card lifts on 2 frames under 250 ms with either inside or world ready; object-count probes opt-in */
    {
        "6605ab20e568dda3861e6cbfe7f5878927ee317d",
        UINT64_C(0x21d5ea0),
        UINT64_C(0x23239c4),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Loading card lifts when the player is inside and the world reports ready; no frame-settle heuristic */
    {
        "9b6268777724b6d8c7813fb6fb40d2c455a7696d",
        UINT64_C(0x21d5ea8),
        UINT64_C(0x23239cc),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* A press cannot activate a window opened by the same press; loading card bounded by frames and hard caps */
    {
        "a9f945255f2988df849c024e6cb2c34a8d88dffb",
        UINT64_C(0x21d5548),
        UINT64_C(0x2322f90),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Loading card lifts on a plain timer after OnLoad; A on a cursor-hovered row clicks that row */
    {
        "9b07c93af55d81ad15841e0259f3ff2da411fc85",
        UINT64_C(0x21d5594),
        UINT64_C(0x2322fdc),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Loading card: fixed-size black cover and the controller cursor hidden while it is up */
    {
        "2c0dab779c4f80e17d340ff15e360e94f31fc761",
        UINT64_C(0x21d5938),
        UINT64_C(0x2323380),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Cursor suppressed per frame while the card is up; opt-in frame-gap timeline for the post-load freeze */
    {
        "553785a9595d89cc9e441fb2e8946de17cf1540b",
        UINT64_C(0x21d5e34),
        UINT64_C(0x232387c),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Each load is tagged with its serial and location so freeze samples are compared per location */
    {
        "65fedb4da29f09505c6018663eccc79486cf0058",
        UINT64_C(0x21d68ac),
        UINT64_C(0x23242f4),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Save-load phase timeline: shed, data, restore-position, dungeon build, respawn wait, restore-world */
    {
        "861a26b74e1177e80ba70848a571c1e574cd972f",
        UINT64_C(0x21d70d4),
        UINT64_C(0x2324c18),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Loading card covers the whole measured 31 s load and lifts on OnLoad plus smooth frames; cursor suppressed in LateUpdate */
    {
        "1e31d079c073eb1be472dcc26eae5f13a94ee576",
        UINT64_C(0x21d7100),
        UINT64_C(0x2324c44),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Loading card removed; entry points kept as no-ops so call sites stay unchanged */
    {
        "28e649c74cd05e6589467745a8fb0bb91ebca68e",
        UINT64_C(0x21d66ec),
        UINT64_C(0x232430c),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Save-load timeline split into prelude, deserialize, faction, quest, conversation, notebook, variants, respawn teleport and interior build */
    {
        "363cf13be06c51f5c309d60617c77d16e455f8ac",
        UINT64_C(0x21d68e8),
        UINT64_C(0x2324634),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Conversation save data is parsed on a worker thread during the load and applied right after it */
    {
        "838c1d7242f4f8ec1d511efd9da1c287205ea6d2",
        UINT64_C(0x21d6ce0),
        UINT64_C(0x2324a2c),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Camera draws black for the whole save load so no half-built frame is ever presented */
    {
        "986b7998775d603557e2bd2f716f09e195c9d81f",
        UINT64_C(0x21d733c),
        UINT64_C(0x2325088),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Full-screen IMGUI load cover at top depth; camera mask removed because it did not hide the world */
    {
        "a7dd8d85df7ebb3e02b98ad5a20cf71439600eaf",
        UINT64_C(0x21d7654),
        UINT64_C(0x23253a0),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Conversation state is applied while the load cover is still up; cover lifts after it */
    {
        "5925cadbe54cd6036d8018a547834569f8417679",
        UINT64_C(0x21d764c),
        UINT64_C(0x2325398),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Conversation state is applied while the load cover is still up; cover lifts after it */
    {
        "9ead6424e7178457241474315215c338bc23bc58",
        UINT64_C(0x21d81dc),
        UINT64_C(0x2325f28),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* LOADING label on the cover; cover also spans door transitions */
    {
        "0216d49909e45880aa6cd7f6023e012d126e2d4f",
        UINT64_C(0x21d852c),
        UINT64_C(0x23262d0),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* LOADING label visible on the cover; cover spans interior entry and dungeon build */
    {
        "4bca49071c97085a5c55a4aeafd28b86ade50804",
        UINT64_C(0x21d8954),
        UINT64_C(0x2326b1c),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* LOADING label visible on the cover; cover spans interior entry and dungeon build */
    {
        "c14e8d920b0184127463cac92f20fcb57620a738",
        UINT64_C(0x21d8bb4),
        UINT64_C(0x2326d7c),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* LOADING label visible on the cover; cover spans interior entry and dungeon build */
    {
        "927cc0cf029d9f393950e6e2b9d68e58229bed36",
        UINT64_C(0x21d96dc),
        UINT64_C(0x232837c),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* LOADING label visible on the cover; cover spans interior entry and dungeon build */
    {
        "0c3047921e2aa47cd7dd02289bec91eb1ba029fa",
        UINT64_C(0x21d9fa4),
        UINT64_C(0x2328c44),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* LOADING label visible on the cover; cover spans interior entry and dungeon build */
    {
        "23d2f8169b505e5218d9b2044af07748d598fa99",
        UINT64_C(0x21da2b4),
        UINT64_C(0x2328f54),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* LOADING label visible on the cover; cover spans interior entry and dungeon build */
    {
        "2616bf94b5fc9047914d0257f098733618ff45b3",
        UINT64_C(0x21da2c8),
        UINT64_C(0x2328f68),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* LOADING label visible on the cover; cover spans interior entry and dungeon build */
    {
        "690cf7189fff99087c7664ad029e30c0c6998d82",
        UINT64_C(0x21dadb4),
        UINT64_C(0x2329c98),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* LOADING label visible on the cover; cover spans interior entry and dungeon build */
    {
        "88d0c2593837328a24616d0a853b2866a2143b56",
        UINT64_C(0x21daf18),
        UINT64_C(0x2329e04),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* LOADING label visible on the cover; cover spans interior entry and dungeon build */
    {
        "c257b624452be4d839dceb4364e521250f6b04e1",
        UINT64_C(0x21db204),
        UINT64_C(0x232a0f0),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* LOADING label visible on the cover; cover spans interior entry and dungeon build */
    {
        "bd0b7bec0815ff780164fba5c4cc0f1f6b56d2f9",
        UINT64_C(0x21db2dc),
        UINT64_C(0x232a1c8),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* LOADING label visible on the cover; cover spans interior entry and dungeon build */
    {
        "5afa0bd591ae25d17a23f2c98fce68ab1669a3e3",
        UINT64_C(0x21db314),
        UINT64_C(0x232a200),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* LOADING label visible on the cover; cover spans interior entry and dungeon build */
    {
        "3e580497ac71af5bfc9b4dcc7c437e87dc4b6ef2",
        UINT64_C(0x21db2f4),
        UINT64_C(0x232a1e0),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* LOADING label visible on the cover; cover spans interior entry and dungeon build */
    {
        "53300902e1942a78525b68682cc411f1b3f959cc",
        UINT64_C(0x21db790),
        UINT64_C(0x232a67c),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* LOADING label visible on the cover; cover spans interior entry and dungeon build */
    {
        "12c1b7dc8883324076a9c29fdd93b5096516a8ad",
        UINT64_C(0x21dbd30),
        UINT64_C(0x232ac1c),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* LOADING label visible on the cover; cover spans interior entry and dungeon build */
    {
        "aae43623adcc5436e70257c4fbfbd6ddb264731b",
        UINT64_C(0x21dbd78),
        UINT64_C(0x232ac64),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* LOADING label visible on the cover; cover spans interior entry and dungeon build */
    {
        "72862f497d29475bb4e2ad480eab34722bf79a58",
        UINT64_C(0x21dc0b0),
        UINT64_C(0x232af9c),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* LOADING label visible on the cover; cover spans interior entry and dungeon build */
    {
        "5e5efadf18f63c986cedd6f641a5f94405347c8e",
        UINT64_C(0x21dd408),
        UINT64_C(0x232c2f4),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* LOADING label visible on the cover; cover spans interior entry and dungeon build */
    {
        "0ab6b1f1054b1c14061739809c47cf8aca88093f",
        UINT64_C(0x21dd7e0),
        UINT64_C(0x232c6cc),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* LOADING label visible on the cover; cover spans interior entry and dungeon build */
    {
        "f7d66593887ae35701d8a55a1c17912615314b23",
        UINT64_C(0x21dd8c8),
        UINT64_C(0x232c7b4),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* LOADING label visible on the cover; cover spans interior entry and dungeon build */
    {
        "b885b8dd749aa4b71ea0c77256a7f81be575006d",
        UINT64_C(0x21de0d0),
        UINT64_C(0x232cfd4),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* LOADING label visible on the cover; cover spans interior entry and dungeon build */
    {
        "1d87590757f90021bc544f70237e1fc149ce5d33",
        UINT64_C(0x21de100),
        UINT64_C(0x232d030),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* LOADING label visible on the cover; cover spans interior entry and dungeon build */
    {
        "5079dbe9816246126a57a13c2a2225fa2019f1e6",
        UINT64_C(0x21de100),
        UINT64_C(0x232d030),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* LOADING label visible on the cover; cover spans interior entry and dungeon build */
    {
        "ab794df12506dfa597c56f97514060dcfa2d3d46",
        UINT64_C(0x21de130),
        UINT64_C(0x232d0f4),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* LOADING label visible on the cover; cover spans interior entry and dungeon build */
    {
        "aaa4f03bd933e896c3c8f0c81d394be1e44e6f49",
        UINT64_C(0x21de128),
        UINT64_C(0x232d094),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* LOADING label visible on the cover; cover spans interior entry and dungeon build */
    {
        "4e476c1a32cf7e007ccd39a654e57c090683b988",
        UINT64_C(0x21de180),
        UINT64_C(0x232d0d8),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* LOADING label visible on the cover; cover spans interior entry and dungeon build */
    {
        "56f65fc5af54851dd4b4581388d993c4edc8d267",
        UINT64_C(0x21de1bc),
        UINT64_C(0x232d114),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* texture defaults medium/8x8 in the menu, console and prepare-all */
    {
        "9a66cebb6770a4c744408b886ea7392a24d003e0",
        UINT64_C(0x21de1bc),
        UINT64_C(0x232d114),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* block-size description matches the 8x8 default */
    {
        "fc7fa10f8db701a482e9e9380e4b637055778730",
        UINT64_C(0x21de1bc),
        UINT64_C(0x232d114),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* prepare-all enables ASTC/Array/FAR and class skills text scale */
    {
        "9a5f9d00d3535a9a5a23bc45f18a07e6bf295cfa",
        UINT64_C(0x21de464),
        UINT64_C(0x232d3bc),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* exterior transition holds the cover until StreamingWorld is initialised */
    {
        "a6aec88d68231c8cd7358ae03c500270467d6086",
        UINT64_C(0x21de704),
        UINT64_C(0x232d9b0),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* exterior cover no longer waits on IsInit, memory governor tag guard, batched texture fsync, ASTC variant gate */
    {
        "d7a89bf4c1834138e5ad55b6ae5cd007e5dfde71",
        UINT64_C(0x21defd4),
        UINT64_C(0x232df2c),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* dungeon exit cover waits for the player terrain and a long calm window */
    {
        "bb879bf8de11f4c3868219fbf12202aca503d357",
        UINT64_C(0x21df4e4),
        UINT64_C(0x232ea1c),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* audit wave 2: loader and managed fixes, unmodified gameplay path */
    {
        "00d300bd162ea30a5f2462d457f546a64bcfdbbc",
        UINT64_C(0x21f2ccc),
        UINT64_C(0x2341f18),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* cursor seed at screen centre for pointer-less runtime; ASTC probe format fix */
    {
        "eec31708a5bdc5c9da56636552688faa2ed1899a",
        UINT64_C(0x21f2f24),
        UINT64_C(0x2342170),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* controller cursor drawn above DFU windows; seed and ASTC fix retained */
    {
        "c80ad7a8aa522ea77258d73d97444cf7d8a11e9f",
        UINT64_C(0x21f2f24),
        UINT64_C(0x2342188),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* controller cursor drawn after the DFU window layer */
    {
        "1b52af5ad9349e0dec19a9f558e1c77a6c104c56",
        UINT64_C(0x21f2ff8),
        UINT64_C(0x23422e0),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* batch A: 337 base plus input and UI fixes with the controller cursor */
    {
        "01a61e66757d4fed44fd05d071fc9014c69b404d",
        UINT64_C(0x21dec14),
        UINT64_C(0x232db00),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* cursor-only candidate: 337 base plus the controller cursor */
    {
        "ad409e1eabe1f6f6fa5cccfadc873b5053314c35",
        UINT64_C(0x21dda24),
        UINT64_C(0x232c9ac),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* cursor session per window: hidden until stick or D-pad, recentred on window change */
    {
        "426bef2357ff01cef1f18c4a41276e3130672bbe",
        UINT64_C(0x21ddbbc),
        UINT64_C(0x232cc08),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* cursor arming on the real D-pad buttons; drift threshold; visible in lists on input */
    {
        "fa77aed802be12de40bb48c85c553aa1b1a7a2db",
        UINT64_C(0x21ddbc8),
        UINT64_C(0x232ccd0),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* cursor arms on a real position change so D-pad reveals it */
    {
        "0c3f8848860034c45897952c438370f89cea1100",
        UINT64_C(0x21ddbcc),
        UINT64_C(0x232cd00),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* batch B: streaming, cooker, FAR and tier fixes on the 337 gameplay base */
    {
        "52a3850b08f01b02ab78814614c969a88c16b079",
        UINT64_C(0x21f11e8),
        UINT64_C(0x234031c),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* cursor hidden on window change, visible after left-stick input */
    {
        "41009e67caf3ce8bbc9d75a67e907efef64e0a6a",
        UINT64_C(0x21dd9bc),
        UINT64_C(0x232c8b0),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* cursor gate by surface: hide on window change, show on D-pad or stick */
    {
        "18994beb0fe07e811a634ab136843711ff0533f7",
        UINT64_C(0x21dda24),
        UINT64_C(0x232c918),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* points screen: bounded A/D-pad input diagnostic */
    {
        "934a582ab7fc11b74afd96943e4f01e2148dcd36",
        UINT64_C(0x21ddf04),
        UINT64_C(0x232cdf8),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* stick-owned cursor redrawn after the window; OnGUI prologue unchanged */
    {
        "167f4969b066997de6ebb07b5fafb181db32b680",
        UINT64_C(0x21de004),
        UINT64_C(0x232d104),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* one cursor gate: armed by input, hidden in the world, no window-change reset */
    {
        "8507f168b03901f8aaec2457e3335feead9ce8d8",
        UINT64_C(0x21dd990),
        UINT64_C(0x232c9c8),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* stick-owned pointer redraw after the window; D-pad and world stay hidden */
    {
        "369f7769f5e62b3b06f251042d352e8cd37ed3fb",
        UINT64_C(0x21dda70),
        UINT64_C(0x232cbbc),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* cursorPointerGrant channel: stick pointer survives A, D-pad and world stay hidden */
    {
        "162dde2c053a407211fc51e29adc7f83487f2853",
        UINT64_C(0x21dd9dc),
        UINT64_C(0x232cb10),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* late pointer draw keyed on the native grant, not UsingController */
    {
        "cd230c182752a35855298b137a4ccafdb88e5018",
        UINT64_C(0x21dd9dc),
        UINT64_C(0x232cb08),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* late pointer draw fills the gap when UsingController collapsed */
    {
        "1a4203c994deba753a990a53d60cb0a59e29d046",
        UINT64_C(0x21dd9dc),
        UINT64_C(0x232cb18),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* single grant-based pointer draw path */
    {
        "f70901c38afafa4bcdc56bffd39d96aa588e1ac0",
        UINT64_C(0x21dd9dc),
        UINT64_C(0x232caa0),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* inventory info marquee and tab-switch hover re-announce */
    {
        "1507986d81dce2bed9ee53977db7f4b9518fec4b",
        UINT64_C(0x21de36c),
        UINT64_C(0x232d4b4),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* history book log-sized text and right-stick paging */
    {
        "a93d27719d5e53036ffbea5cfc13fa0047677aaa",
        UINT64_C(0x21de454),
        UINT64_C(0x232da20),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* spellbook hides the pointer on open and pre-selects the last cast spell */
    {
        "0367e3951282caddcec015f7f25630ccc4ab014e",
        UINT64_C(0x21de4c4),
        UINT64_C(0x232dc10),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* keybinds chord: axis deadzone, secondary combos, held buffer */
    {
        "280266b7f9dc28eee145228a7e2b436f47c4418d",
        UINT64_C(0x21de4c4),
        UINT64_C(0x232dc98),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* FAR build trace measurement */
    {
        "ab41fcec7e1ebe8d13bb834a9ff78742ce7b93ab",
        UINT64_C(0x21deaf4),
        UINT64_C(0x232e2c8),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* skip the runtime FAR verify build during gameplay */
    {
        "8e9411da8d2f35cbdaff5f08069e2fb17e07e687",
        UINT64_C(0x21dedb0),
        UINT64_C(0x232e584),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* FAR index prewarm off the main thread */
    {
        "9d78b38d8f5c6744de163bb078b6380a7bfd7e82",
        UINT64_C(0x21df374),
        UINT64_C(0x232eb48),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* P187-137/246: atlas reuse and FAR validation cache retention */
    {
        "9963541da89f79e466b6920a7d3cde548d4be316",
        UINT64_C(0x21e76c8),
        UINT64_C(0x2336e9c),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* P190: setup-wizard text scale + save/load list wrap */
    {
        "f170f895b2d5131858b964409b90c92ce6de5477",
        UINT64_C(0x21e7b88),
        UINT64_C(0x2337ab4),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* P191: advanced-settings text scale */
    {
        "91d3c7b11598cac902c93acbfaa532f96e2438bc",
        UINT64_C(0x21e8370),
        UINT64_C(0x2337cfc),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* P193: exterior RMB block draw-call batch (lab gate) */
    {
        "2f343109ef17dd02cff173c20067a6ae7e1c3f68",
        UINT64_C(0x21f8eb0),
        UINT64_C(0x234883c),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* P193b: Array-aware exterior RMB block batch (lab gate) */
    {
        "a1a3af357a61d48bf796460bac5fc037e5bae711",
        UINT64_C(0x21fe728),
        UINT64_C(0x234e0b4),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* P193c: tier release before Array presentation capture (lab gate) */
    {
        "06136a55d665d2e2cc589b40f895b792b37924ef",
        UINT64_C(0x21feab4),
        UINT64_C(0x234e440),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* stick-driven cursor survives A activation; D-pad lists keep the native hide */
    {
        "f84fd76990cbe33dcd320728e964f5c71c3d913d",
        UINT64_C(0x21ddf38),
        UINT64_C(0x232cfbc),
        snap_owner_on_gui_guard_ui277,
        snap_owner_listbox_draw_guard_stock,
    },
    /* LOADING label visible on the cover; cover spans interior entry and dungeon build */
    {
        "488ddac30cf524b288614405ca3d3029c28f75fe",
        UINT64_C(0x21dd8a4),
        UINT64_C(0x232c790),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
    /* Clamp list rows to the component height so scaled text stays inside its frame */
    {
        "25907520624bc4067ea978a0433a3f13090b40d4",
        UINT64_C(0x21b8038),
        UINT64_C(0x23054d4),
        snap_owner_on_gui_guard_stp_x21,
        snap_owner_listbox_draw_guard_stock,
    },
};

/* The owner OnGUI hook replaces the first prologue instruction, so its
 * trampoline must reserve the same amount of stack as that instruction.
 * Most admitted owners use STR X30,[SP,#-32]!.  The 2026-10-28 05:18 Compact
 * build uses STR X30,[SP,#-48]!, while the corrected 09:03 full-manager build
 * returns to the 32-byte prologue.  The 2026-11-08 11:19 UI build uses
 * STP X30,X21,[SP,#-32]! and therefore also restores x21 from [sp, #8].
 * Keep this contract exact and fail closed for any future unrecognized
 * prologue. */
static uint32_t snap_owner_hook_stack_frame_size(
    const snap_owner_hook_profile *profile)
{
    static const unsigned char frame_32_guard[sizeof(uint32_t)] = {
        0xfe, 0x0f, 0x1e, 0xf8,
    };
    static const unsigned char frame_48_guard[sizeof(uint32_t)] = {
        0xfe, 0x0f, 0x1d, 0xf8,
    };
    static const unsigned char frame_32_x21_guard[sizeof(uint32_t)] = {
        0xfe, 0x57, 0xbe, 0xa9,
    };
    /* Family 351 (UI277) enters OnGUI with stp d11,d10,[sp,#-64]!. */
    static const unsigned char frame_64_d11_d10_guard[sizeof(uint32_t)] = {
        0xeb, 0x2b, 0xbc, 0x6d,
    };

    if (!profile)
        return 0;
    if (memcmp(profile->on_gui_guard, frame_32_guard,
               sizeof(frame_32_guard)) == 0)
        return 32;
    if (memcmp(profile->on_gui_guard, frame_48_guard,
               sizeof(frame_48_guard)) == 0)
        return 48;
    if (memcmp(profile->on_gui_guard, frame_32_x21_guard,
               sizeof(frame_32_x21_guard)) == 0)
        return 32;
    if (memcmp(profile->on_gui_guard, frame_64_d11_d10_guard,
               sizeof(frame_64_d11_d10_guard)) == 0)
        return 64;
    return 0;
}

int dfu_ui_snap_owner_hook_profile_lookup(
    const char *build_id, dfu_ui_snap_owner_hook_profile_info *profile_out)
{
    size_t index;

    if (!profile_out)
        return 0;
    memset(profile_out, 0, sizeof(*profile_out));
    if (!build_id)
        return 0;
    for (index = 0;
         index < sizeof(snap_owner_hook_profiles) /
                    sizeof(snap_owner_hook_profiles[0]);
         ++index) {
        const snap_owner_hook_profile *profile =
            &snap_owner_hook_profiles[index];
        uint32_t stack_frame_size;

        if (strcmp(build_id, profile->build_id) != 0)
            continue;
        stack_frame_size = snap_owner_hook_stack_frame_size(profile);
        if (stack_frame_size == 0)
            return 0;
        profile_out->build_id = profile->build_id;
        profile_out->on_gui_vma = (uint64_t)profile->on_gui_vma;
        profile_out->listbox_draw_vma =
            (uint64_t)profile->listbox_draw_vma;
        profile_out->on_gui_stack_frame_size = stack_frame_size;
        memcpy(profile_out->on_gui_guard, profile->on_gui_guard,
               sizeof(profile_out->on_gui_guard));
        memcpy(profile_out->listbox_draw_guard,
               profile->listbox_draw_guard,
               sizeof(profile_out->listbox_draw_guard));
        return 1;
    }
    return 0;
}

#if defined(__aarch64__)
static const snap_owner_hook_profile *snap_owner_hook_profile_active;
static int snap_owner_hook_armed;
static int snap_owner_listbox_draw_hook_armed;
uintptr_t dfu_ui_snap_owner_hook_continuation;
uintptr_t dfu_ui_snap_listbox_draw_hook_continuation;
uintptr_t dfu_ui_snap_owner_hook_stack_frame_size;
extern void dfu_ui_snap_owner_hook_entry(void);
extern void dfu_ui_snap_listbox_draw_hook_entry(void);

static const snap_owner_hook_profile *snap_find_owner_hook_profile(
    const char *module_path)
{
    size_t index;

    if (!module_path)
        return NULL;
    for (index = 0;
         index < sizeof(snap_owner_hook_profiles) /
                    sizeof(snap_owner_hook_profiles[0]);
         ++index) {
        if (dfu_file_build_id_matches(
                module_path, snap_owner_hook_profiles[index].build_id))
            return &snap_owner_hook_profiles[index];
    }
    return NULL;
}
#endif

int dfu_ui_snap_owner_hooks_are_armed(int require_on_gui)
{
#if defined(__aarch64__)
    return snap_owner_listbox_draw_hook_armed &&
           (!require_on_gui ||
            (snap_owner_hook_armed && snap_owner_hook_profile_active &&
             dfu_ui_snap_owner_hook_stack_frame_size ==
                 snap_owner_hook_stack_frame_size(
                     snap_owner_hook_profile_active)));
#else
    (void)require_on_gui;
    return 0;
#endif
}

enum {
    SNAP_LIST_NOT_APPLICABLE = 0,
    SNAP_LIST_MOVED = 1,
    SNAP_LIST_BOUNDARY = 2,
    SNAP_LIST_BLOCKED = 3,
};

enum {
    SNAP_STANDARD_LIST_B_NOT_PICKER = 0,
    SNAP_STANDARD_LIST_B_ADMITTED = 1,
    SNAP_STANDARD_LIST_B_FAIL_CLOSED = 2,
};

static int snap_diagnostics_enabled(void)
{
    const char *setting = getenv("DFU_UI_SNAP_DIAGNOSTICS");

    return setting && strcmp(setting, "1") == 0 && dfu_diag_is_active();
}

static int snap_a_trace_count;

/* Bounded activation trace, dormant unless DFU_SNAP_A_TRACE=1. */
static void snap_a_trace(dfu_ui_snap *state, const char *stage)
{
    if (!getenv("DFU_SNAP_A_TRACE") || snap_a_trace_count >= 80)
        return;
    ++snap_a_trace_count;
    fprintf(stderr,
            "[PRV2 SNAP-A] n=%d stage=%s list_row=%d list_index=%d box=%p\n",
            snap_a_trace_count, stage,
            state ? state->selected_is_list_row : -1,
            state ? state->selected_list_index : -1,
            state ? state->selected_listbox : NULL);
}

static void snap_diag(dfu_ui_snap *state, const char *event,
                      dfu_ui_snap_direction direction, size_t target_count,
                      const char *result)
{
    char detail[256];

    if (!state || !event || !result || !snap_diagnostics_enabled() ||
        state->diagnostics_count >= DFU_UI_SNAP_DIAGNOSTIC_MAX_EVENTS)
        return;
    ++state->diagnostics_count;
    (void)snprintf(detail, sizeof(detail),
                   "event=%s direction=%d targets=%zu result=%s",
                   event, (int)direction, target_count, result);
    dfu_diag_emit("ui-snap", detail);
}

static void snap_diag_list_mode(dfu_ui_snap *state, const char *event,
                                int visible, int read_ok, int write_ok)
{
    char detail[256];

    if (!state || !event || !snap_diagnostics_enabled() ||
        state->diagnostics_count >= DFU_UI_SNAP_DIAGNOSTIC_MAX_EVENTS)
        return;
    ++state->diagnostics_count;
    (void)snprintf(
        detail, sizeof(detail),
        "event=%s mode=%d cursor_visible=%d read=%d write=%d "
        "pointer=%.1f,%.1f selected_is_list_row=%d list_index=%d",
        event, state->list_mode, visible, read_ok, write_ok,
        (double)state->selected_cursor_x, (double)state->selected_cursor_y,
        state->selected_is_list_row, state->selected_list_index);
    dfu_diag_emit("ui-snap", detail);
}

static void snap_diag_marker(dfu_ui_snap *state, const char *marker,
                             const char *detail_text)
{
    char detail[256];

    if (!state || !marker || !snap_diagnostics_enabled() ||
        state->diagnostics_count >= DFU_UI_SNAP_DIAGNOSTIC_MAX_EVENTS)
        return;
    ++state->diagnostics_count;
    if (detail_text && *detail_text)
        (void)snprintf(detail, sizeof(detail), "event=%s %s", marker,
                       detail_text);
    else
        (void)snprintf(detail, sizeof(detail), "event=%s", marker);
    dfu_diag_emit("ui-snap", detail);
}

static void *snap_invoke(dfu_osk *owner, void *method, void *object,
                         void **parameters, int *ok)
{
    void *exception = NULL;
    void *result;

    if (ok)
        *ok = 0;
    if (!owner || !method || !owner->api.runtime_invoke)
        return NULL;
    result = owner->api.runtime_invoke(method, object, parameters, &exception);
    if (exception)
        return NULL;
    if (ok)
        *ok = 1;
    return result;
}

static int snap_read_bool(dfu_osk *owner, void *method, void *object,
                          int *value)
{
    void *boxed;
    void *unboxed;
    int ok;
    unsigned char result = 0;

    if (!value)
        return 0;
    boxed = snap_invoke(owner, method, object, NULL, &ok);
    if (!ok || !boxed || !owner->api.object_unbox)
        return 0;
    unboxed = owner->api.object_unbox(boxed);
    if (!unboxed)
        return 0;
    memcpy(&result, unboxed, sizeof(result));
    *value = result != 0;
    return 1;
}

static int snap_read_cursor_visible(dfu_ui_snap *state, void *input_manager,
                                    int *value)
{
    unsigned char managed_value = 0;

    if (!state || !state->owner || !input_manager || !value ||
        !state->cursor_visible_field || !state->owner->api.field_get_value)
        return 0;
    state->owner->api.field_get_value(input_manager,
                                      state->cursor_visible_field,
                                      &managed_value);
    *value = managed_value != 0;
    return 1;
}

static int snap_write_cursor_visible(dfu_ui_snap *state, void *input_manager,
                                     int value)
{
    unsigned char managed_value;
    unsigned char verify_value = 0;

    if (!state || !state->owner || !input_manager ||
        !state->cursor_visible_offset_valid ||
        !state->cursor_visible_field || !state->owner->api.field_get_value)
        return 0;
    managed_value = value != 0;
    memcpy((unsigned char *)input_manager + state->cursor_visible_offset,
           &managed_value, sizeof(managed_value));
    state->owner->api.field_get_value(input_manager,
                                      state->cursor_visible_field,
                                      &verify_value);
    return verify_value == managed_value;
}

/* Optional channel: publishes whether the stick still owns the pointer.
 * A payload without this field keeps the stock behaviour (no late draw). */
static int snap_write_cursor_grant(dfu_ui_snap *state, void *input_manager,
                                   int value)
{
    unsigned char managed_value;
    unsigned char verify_value = 0;

    if (!state || !state->owner || !input_manager ||
        !state->cursor_grant_offset_valid || !state->cursor_grant_field ||
        !state->owner->api.field_get_value)
        return 0;
    managed_value = value != 0;
    memcpy((unsigned char *)input_manager + state->cursor_grant_offset,
           &managed_value, sizeof(managed_value));
    state->owner->api.field_get_value(input_manager,
                                      state->cursor_grant_field,
                                      &verify_value);
    return verify_value == managed_value;
}

static int snap_clear_component_pointer_state(dfu_ui_snap *state, void *object)
{
    unsigned char cleared = 0u;

    if (!state || !object || !state->component_pointer_state_offsets_valid)
        return 0;
    memcpy((unsigned char *)object + state->component_mouse_over_offset,
           &cleared, sizeof(cleared));
    memcpy((unsigned char *)object +
               state->component_left_mouse_was_held_down_offset,
           &cleared, sizeof(cleared));
    return 1;
}

static int snap_apply_live_cursor(dfu_ui_snap *state, void *input_manager,
                                  int hide)
{
    snap_vector2 position;
    snap_rect_value cursor_rect;
    unsigned char using_controller = 1u;
    unsigned char cursor_visible = 0u;

    if (!state || !input_manager || !state->live_cursor_valid ||
        !state->cursor_offsets_valid)
        return 0;
    position.x = state->live_cursor_x;
    position.y = state->live_cursor_y;
    cursor_rect.x = state->live_cursor_rect_x;
    cursor_rect.y = state->live_cursor_rect_y;
    cursor_rect.width = state->live_cursor_rect_width;
    cursor_rect.height = state->live_cursor_rect_height;
    memcpy((unsigned char *)input_manager + state->cursor_position_offset,
           &position, sizeof(position));
    memcpy((unsigned char *)input_manager + state->cursor_rect_offset,
           &cursor_rect, sizeof(cursor_rect));
    memcpy((unsigned char *)input_manager +
               state->cursor_using_controller_offset,
           &using_controller, sizeof(using_controller));
    if (hide) {
        if (!state->cursor_visible_offset_valid)
            return 0;
        memcpy((unsigned char *)input_manager + state->cursor_visible_offset,
               &cursor_visible, sizeof(cursor_visible));
    }
    return 1;
}

static int snap_clear_list_hover(dfu_ui_snap *state, void *listbox)
{
    int32_t no_highlight = -1;
    int32_t verify = 0;

    if (!state || !listbox ||
        !state->listbox_highlighted_index_offset_valid ||
        !state->owner || !state->owner->api.field_get_value)
        return 0;
    memcpy((unsigned char *)listbox +
               state->listbox_highlighted_index_offset,
           &no_highlight, sizeof(no_highlight));
    state->owner->api.field_get_value(
        listbox, state->listbox_highlighted_index_field, &verify);
    return verify == no_highlight;
}

static int snap_class_semantic_selection_active(const dfu_ui_snap *state)
{
    return state && state->class_window && !state->class_pointer_owned &&
           state->list_mode && state->selected_is_list_row &&
           state->selected_listbox && state->selected_identity != 0;
}

static void snap_reapply_live_list_cursor(dfu_ui_snap *state)
{
    if (!state || !state->list_mode || !state->selected_is_list_row)
        return;
    if (snap_class_semantic_selection_active(state)) {
        (void)snap_clear_list_hover(state, state->selected_listbox);
        return;
    }
    if (!state->live_input_manager || !state->live_cursor_valid)
        return;
    (void)snap_apply_live_cursor(state, state->live_input_manager, 1);
    (void)snap_clear_list_hover(state, state->selected_listbox);
}

static int snap_read_i32(dfu_osk *owner, void *method, void *object,
                         int32_t *value)
{
    void *boxed;
    void *unboxed;
    int ok;

    if (!value)
        return 0;
    boxed = snap_invoke(owner, method, object, NULL, &ok);
    if (!ok || !boxed || !owner->api.object_unbox)
        return 0;
    unboxed = owner->api.object_unbox(boxed);
    if (!unboxed)
        return 0;
    memcpy(value, unboxed, sizeof(*value));
    return 1;
}

static int snap_read_vector2(dfu_osk *owner, void *method, void *object,
                             snap_vector2 *value)
{
    void *boxed;
    void *unboxed;
    int ok;

    if (!value)
        return 0;
    boxed = snap_invoke(owner, method, object, NULL, &ok);
    if (!ok || !boxed || !owner->api.object_unbox)
        return 0;
    unboxed = owner->api.object_unbox(boxed);
    if (!unboxed)
        return 0;
    memcpy(value, unboxed, sizeof(*value));
    return isfinite(value->x) && isfinite(value->y);
}

static int snap_read_rect(dfu_osk *owner, void *method, void *object,
                          dfu_ui_snap_rect *rect)
{
    void *boxed;
    void *unboxed;
    int ok;
    snap_rect_value value;

    if (!rect)
        return 0;
    boxed = snap_invoke(owner, method, object, NULL, &ok);
    if (!ok || !boxed || !owner->api.object_unbox)
        return 0;
    unboxed = owner->api.object_unbox(boxed);
    if (!unboxed)
        return 0;
    memcpy(&value, unboxed, sizeof(value));
    rect->x = value.x;
    rect->y = value.y;
    rect->width = value.width;
    rect->height = value.height;
    return 1;
}

static int snap_read_color(dfu_osk *owner, void *method, void *object,
                           snap_color_value *color)
{
    void *boxed;
    void *unboxed;
    int ok;

    if (!color)
        return 0;
    boxed = snap_invoke(owner, method, object, NULL, &ok);
    if (!ok || !boxed || !owner->api.object_unbox)
        return 0;
    unboxed = owner->api.object_unbox(boxed);
    if (!unboxed)
        return 0;
    memcpy(color, unboxed, sizeof(*color));
    return isfinite(color->r) && isfinite(color->g) && isfinite(color->b) &&
           isfinite(color->a);
}

static int snap_write_color(dfu_osk *owner, void *method, void *object,
                            const snap_color_value *color)
{
    void *parameters[1];
    int ok;

    if (!owner || !method || !object || !color)
        return 0;
    parameters[0] = (void *)color;
    (void)snap_invoke(owner, method, object, parameters, &ok);
    return ok;
}

static int snap_read_i32_field(dfu_osk *owner, void *object, void *field,
                               int32_t *value)
{
    if (!owner || !object || !field || !value || !owner->api.field_get_value)
        return 0;
    *value = 0;
    owner->api.field_get_value(object, field, value);
    return 1;
}

static int snap_read_bool_field(dfu_osk *owner, void *object, void *field,
                                int *value)
{
    unsigned char managed_value = 0;

    if (!owner || !object || !field || !value ||
        !owner->api.field_get_value)
        return 0;
    owner->api.field_get_value(object, field, &managed_value);
    *value = managed_value != 0;
    return 1;
}

static int snap_read_vector2_field(dfu_osk *owner, void *object, void *field,
                                   snap_vector2 *value)
{
    if (!owner || !object || !field || !value ||
        !owner->api.field_get_value)
        return 0;
    memset(value, 0, sizeof(*value));
    owner->api.field_get_value(object, field, value);
    return isfinite(value->x) && isfinite(value->y);
}

static int snap_offset(uint32_t offset, uint32_t *destination)
{
    if (!destination || offset == UINT32_MAX || offset > UINT32_C(0x00100000))
        return 0;
    *destination = offset;
    return 1;
}

/* Optional wizard/advanced handles.  Kept out of the mandatory gate so a
 * payload without them still configures, but re-tried on later resolve
 * calls if an early attempt latched NULL (configured is a one-way latch
 * for the mandatory set). */
static void snap_resolve_wizard_handles(dfu_ui_snap *state, dfu_osk *owner,
                                        const char *ui_namespace)
{
    state->checkbox_class = owner->api.class_from_name(
        owner->image, ui_namespace, "Checkbox");
    state->horizontal_slider_class = owner->api.class_from_name(
        owner->image, ui_namespace, "HorizontalSlider");
    state->setup_wizard_window_class = owner->api.class_from_name(
        owner->image, "DaggerfallWorkshop.Game.UserInterfaceWindows",
        "DaggerfallUnitySetupGameWizard");
    state->advanced_settings_window_class = owner->api.class_from_name(
        owner->image, "DaggerfallWorkshop.Game.UserInterfaceWindows",
        "AdvancedSettingsWindow");
    state->setup_wizard_resolution_list_field =
        state->setup_wizard_window_class
        ? owner->api.class_get_field_from_name(
              state->setup_wizard_window_class, "resolutionList")
        : NULL;
    state->setup_wizard_quality_list_field =
        state->setup_wizard_window_class
        ? owner->api.class_get_field_from_name(
              state->setup_wizard_window_class, "qualityList")
        : NULL;
    state->setup_wizard_test_button_field =
        state->setup_wizard_window_class
        ? owner->api.class_get_field_from_name(
              state->setup_wizard_window_class, "testOrConfirmButton")
        : NULL;
    state->slider_get_value_method = state->horizontal_slider_class
        ? owner->api.class_get_method_from_name(
              state->horizontal_slider_class, "get_Value", 0)
        : NULL;
    state->slider_set_value_method = state->horizontal_slider_class
        ? owner->api.class_get_method_from_name(
              state->horizontal_slider_class, "set_Value", 1)
        : NULL;
    state->slider_scroll_field = state->horizontal_slider_class
        ? owner->api.class_get_field_from_name(
              state->horizontal_slider_class, "scrollIndex")
        : NULL;
    state->slider_total_field = state->horizontal_slider_class
        ? owner->api.class_get_field_from_name(
              state->horizontal_slider_class, "totalUnits")
        : NULL;
    state->slider_display_field = state->horizontal_slider_class
        ? owner->api.class_get_field_from_name(
              state->horizontal_slider_class, "displayUnits")
        : NULL;
}

static int snap_resolve(dfu_ui_snap *state)
{
    static const char ui_namespace[] = "DaggerfallWorkshop.Game.UserInterface";
    dfu_osk *owner;
    void *input_class;

    if (!state || !state->owner)
        return 0;
    if (state->configured) {
        if (!state->checkbox_class || !state->horizontal_slider_class ||
            !state->setup_wizard_window_class ||
            !state->advanced_settings_window_class)
            snap_resolve_wizard_handles(state, state->owner, ui_namespace);
        return 1;
    }
    if (state->resolve_attempts >= DFU_UI_SNAP_MAX_RESOLVE_ATTEMPTS)
        return 0;
    ++state->resolve_attempts;
    owner = state->owner;
    if (!owner->configured || !owner->managed_contract_ready || !owner->image ||
        !owner->api.class_from_name ||
        !owner->api.class_get_method_from_name ||
        !owner->api.class_get_field_from_name || !owner->api.field_get_offset)
        return 0;

    state->panel_class = owner->api.class_from_name(
        owner->image, ui_namespace, "Panel");
    state->button_class = owner->api.class_from_name(
        owner->image, ui_namespace, "Button");
    state->listbox_class = owner->api.class_from_name(
        owner->image, ui_namespace, "ListBox");
    state->class_select_window_class = owner->api.class_from_name(
        owner->image, "DaggerfallWorkshop.Game.UserInterfaceWindows",
        "CreateCharClassSelect");
    state->class_questions_window_class = owner->api.class_from_name(
        owner->image, "DaggerfallWorkshop.Game.UserInterfaceWindows",
        "CreateCharClassQuestions");
    state->character_sheet_window_class = owner->api.class_from_name(
        owner->image, "DaggerfallWorkshop.Game.UserInterfaceWindows",
        "DaggerfallCharacterSheetWindow");
    state->spellbook_window_class = owner->api.class_from_name(
        owner->image, "DaggerfallWorkshop.Game.UserInterfaceWindows",
        "DaggerfallSpellBookWindow");
    state->spellbook_up_field = state->spellbook_window_class
        ? owner->api.class_get_field_from_name(state->spellbook_window_class,
                                               "upButton")
        : NULL;
    state->spellbook_down_field = state->spellbook_window_class
        ? owner->api.class_get_field_from_name(state->spellbook_window_class,
                                               "downButton")
        : NULL;
    state->spellbook_listbox_field = state->spellbook_window_class
        ? owner->api.class_get_field_from_name(state->spellbook_window_class,
                                               "spellsListBox")
        : NULL;
    state->save_window_class = owner->api.class_from_name(
        owner->image, "DaggerfallWorkshop.Game.UserInterfaceWindows",
        "DaggerfallUnitySaveGameWindow");
    state->save_listbox_field = state->save_window_class
        ? owner->api.class_get_field_from_name(state->save_window_class,
                                               "savesList")
        : NULL;
    state->talk_topic_listbox_field = state->talk_window_class
        ? owner->api.class_get_field_from_name(state->talk_window_class,
                                               "listboxTopic")
        : NULL;
    state->talk_conversation_listbox_field = state->talk_window_class
        ? owner->api.class_get_field_from_name(state->talk_window_class,
                                               "listboxConversation")
        : NULL;
    state->message_box_class = owner->api.class_from_name(
        owner->image, "DaggerfallWorkshop.Game.UserInterfaceWindows",
        "DaggerfallMessageBox");
    state->race_select_window_class = owner->api.class_from_name(
        owner->image, "DaggerfallWorkshop.Game.UserInterfaceWindows",
        "CreateCharRaceSelect");
    state->hud_window_class = owner->api.class_from_name(
        owner->image, "DaggerfallWorkshop.Game.UserInterfaceWindows",
        "DaggerfallHUD");
    state->message_box_click_anywhere_field = state->message_box_class
        ? owner->api.class_get_field_from_name(state->message_box_class,
                                               "clickAnywhereToClose")
        : NULL;
    state->vid_player_window_class = owner->api.class_from_name(
        owner->image, "DaggerfallWorkshop.Game.UserInterfaceWindows",
        "DaggerfallVidPlayerWindow");
    state->talk_window_class = owner->api.class_from_name(
        owner->image, ui_namespace, "DaggerfallTalkWindow");
    state->automap_window_class = owner->api.class_from_name(
        owner->image, "DaggerfallWorkshop.Game.UserInterfaceWindows",
        "DaggerfallAutomapWindow");
    state->automap_exterior_window_class = owner->api.class_from_name(
        owner->image, "DaggerfallWorkshop.Game.UserInterfaceWindows",
        "DaggerfallExteriorAutomapWindow");
    state->travel_map_window_class = owner->api.class_from_name(
        owner->image, "DaggerfallWorkshop.Game.UserInterfaceWindows",
        "DaggerfallTravelMapWindow");
    state->fast_travel_popup_class = owner->api.class_from_name(
        owner->image, "DaggerfallWorkshop.Game.UserInterfaceWindows",
        "DaggerfallTravelPopUp");
    state->inventory_window_class = owner->api.class_from_name(
        owner->image, "DaggerfallWorkshop.Game.UserInterfaceWindows",
        "DaggerfallInventoryWindow");
    state->item_maker_window_class = owner->api.class_from_name(
        owner->image, "DaggerfallWorkshop.Game.UserInterfaceWindows",
        "DaggerfallItemMakerWindow");
    state->inventory_item_scroller_class = owner->api.class_from_name(
        owner->image, ui_namespace, "ItemListScroller");
    state->component_class = owner->api.class_from_name(
        owner->image, ui_namespace, "BaseScreenComponent");
    state->collection_class = owner->api.class_from_name(
        owner->image, ui_namespace, "ScreenComponentCollection");
    state->parent_panel_method = owner->api.class_get_method_from_name(
        owner->window_class, "get_ParentPanel", 0);
    state->window_enabled_method = owner->api.class_get_method_from_name(
        owner->window_class, "get_Enabled", 0);
    state->panel_components_method = state->panel_class
        ? owner->api.class_get_method_from_name(state->panel_class,
                                                 "get_Components", 0)
        : NULL;
    state->collection_count_method = state->collection_class
        ? owner->api.class_get_method_from_name(state->collection_class,
                                                 "get_Count", 0)
        : NULL;
    state->collection_item_method = state->collection_class
        ? owner->api.class_get_method_from_name(state->collection_class,
                                                 "get_Item", 1)
        : NULL;
    state->component_enabled_method = state->component_class
        ? owner->api.class_get_method_from_name(state->component_class,
                                                 "get_Enabled", 0)
        : NULL;
    state->component_rectangle_method = state->component_class
        ? owner->api.class_get_method_from_name(state->component_class,
                                                 "get_Rectangle", 0)
        : NULL;
    state->component_position_method = state->component_class
        ? owner->api.class_get_method_from_name(state->component_class,
                                                 "get_Position", 0)
        : NULL;
    state->component_size_method = state->component_class
        ? owner->api.class_get_method_from_name(state->component_class,
                                                 "get_Size", 0)
        : NULL;
    state->component_scale_method = state->component_class
        ? owner->api.class_get_method_from_name(state->component_class,
                                                 "get_Scale", 0)
        : NULL;
    state->component_name_method = state->component_class
        ? owner->api.class_get_method_from_name(state->component_class,
                                                 "get_Name", 0)
        : NULL;
    state->component_mouse_over_bg_get_method = state->component_class
        ? owner->api.class_get_method_from_name(
              state->component_class, "get_MouseOverBackgroundColor", 0)
        : NULL;
    state->component_mouse_over_bg_set_method = state->component_class
        ? owner->api.class_get_method_from_name(
              state->component_class, "set_MouseOverBackgroundColor", 1)
        : NULL;
    /* These fields are consumed by BaseScreenComponent.Update().  They are
     * optional for older owner builds, but when present let the modal
     * boundary discard hover/held-click state computed immediately before the
     * transition was observed. */
    state->component_mouse_over_field = state->component_class
        ? owner->api.class_get_field_from_name(state->component_class,
                                               "mouseOverComponent")
        : NULL;
    state->component_left_mouse_was_held_down_field = state->component_class
        ? owner->api.class_get_field_from_name(
              state->component_class, "leftMouseWasHeldDown")
        : NULL;
    state->listbox_list_items_method = state->listbox_class
        ? owner->api.class_get_method_from_name(state->listbox_class,
                                                 "get_ListItems", 0)
        : NULL;
    state->listbox_scroll_index_method = state->listbox_class
        ? owner->api.class_get_method_from_name(state->listbox_class,
                                                 "get_ScrollIndex", 0)
        : NULL;
    state->listbox_scroll_up_method = state->listbox_class
        ? owner->api.class_get_method_from_name(state->listbox_class,
                                                 "ScrollUp", 0)
        : NULL;
    state->listbox_scroll_down_method = state->listbox_class
        ? owner->api.class_get_method_from_name(state->listbox_class,
                                                 "ScrollDown", 0)
        : NULL;
    state->listbox_rows_displayed_method = state->listbox_class
        ? owner->api.class_get_method_from_name(state->listbox_class,
                                                 "get_RowsDisplayed", 0)
        : NULL;
    state->listbox_row_spacing_method = state->listbox_class
        ? owner->api.class_get_method_from_name(state->listbox_class,
                                                 "get_RowSpacing", 0)
        : NULL;
    state->listbox_font_method = state->listbox_class
        ? owner->api.class_get_method_from_name(state->listbox_class,
                                                 "get_Font", 0)
        : NULL;
    state->listbox_selected_index_method = state->listbox_class
        ? owner->api.class_get_method_from_name(
              state->listbox_class, "get_SelectedIndex", 0)
        : NULL;
    state->listbox_select_index_method = state->listbox_class
        ? owner->api.class_get_method_from_name(state->listbox_class,
                                                 "SelectIndex", 1)
        : NULL;
    state->listbox_select_previous_method = state->listbox_class
        ? owner->api.class_get_method_from_name(state->listbox_class,
                                                 "SelectPrevious", 0)
        : NULL;
    state->listbox_select_next_method = state->listbox_class
        ? owner->api.class_get_method_from_name(state->listbox_class,
                                                 "SelectNext", 0)
        : NULL;
    state->listbox_use_selected_item_method = state->listbox_class
        ? owner->api.class_get_method_from_name(
              state->listbox_class, "UseSelectedItem", 0)
        : NULL;
    state->listbox_vertical_scroll_mode_field = state->listbox_class
        ? owner->api.class_get_field_from_name(
              state->listbox_class, "verticalScrollMode")
        : NULL;
    state->listbox_highlighted_index_field = state->listbox_class
        ? owner->api.class_get_field_from_name(
              state->listbox_class, "highlightedIndex")
        : NULL;
    state->talk_selected_option_field = state->talk_window_class
        ? owner->api.class_get_field_from_name(
              state->talk_window_class, "selectedTalkOption")
        : NULL;
    state->talk_selected_category_field = state->talk_window_class
        ? owner->api.class_get_field_from_name(
              state->talk_window_class, "selectedTalkCategory")
        : NULL;
    state->talk_selected_tone_field = state->talk_window_class
        ? owner->api.class_get_field_from_name(
              state->talk_window_class, "selectedTalkTone")
        : NULL;
    state->talk_tone_button_fields[0] = state->talk_window_class
        ? owner->api.class_get_field_from_name(
              state->talk_window_class, "buttonCheckboxTonePolite")
        : NULL;
    state->talk_tone_button_fields[1] = state->talk_window_class
        ? owner->api.class_get_field_from_name(
              state->talk_window_class, "buttonCheckboxToneNormal")
        : NULL;
    state->talk_tone_button_fields[2] = state->talk_window_class
        ? owner->api.class_get_field_from_name(
              state->talk_window_class, "buttonCheckboxToneBlunt")
        : NULL;
    state->inventory_selected_tab_field = state->inventory_window_class
        ? owner->api.class_get_field_from_name(
              state->inventory_window_class, "selectedTabPage")
        : NULL;
    state->inventory_selected_action_field = state->inventory_window_class
        ? owner->api.class_get_field_from_name(
              state->inventory_window_class, "selectedActionMode")
        : NULL;
    state->inventory_select_action_method = state->inventory_window_class
        ? owner->api.class_get_method_from_name(
              state->inventory_window_class, "SelectActionMode", 1)
        : NULL;
    state->inventory_local_scroller_field = state->inventory_window_class
        ? owner->api.class_get_field_from_name(
              state->inventory_window_class, "localItemListScroller")
        : NULL;
    state->inventory_item_scroller_items_field =
        state->inventory_item_scroller_class
            ? owner->api.class_get_field_from_name(
                  state->inventory_item_scroller_class, "items")
            : NULL;
    if (state->inventory_window_class) {
        static const char *const category_fields[
            DFU_UI_SNAP_INVENTORY_CATEGORY_COUNT] = {
                "weaponsAndArmorButton",
                "magicItemsButton",
                "clothingAndMiscButton",
                "ingredientsButton",
            };
        static const char *const action_fields[
            DFU_UI_SNAP_INVENTORY_ACTION_COUNT] = {
                "wagonButton",
                "infoButton",
                "equipButton",
                "removeButton",
                "useButton",
                "goldButton",
            };

        for (size_t index = 0;
             index < DFU_UI_SNAP_INVENTORY_CATEGORY_COUNT; ++index)
            state->inventory_category_button_fields[index] =
                owner->api.class_get_field_from_name(
                    state->inventory_window_class, category_fields[index]);
        for (size_t index = 0;
             index < DFU_UI_SNAP_INVENTORY_ACTION_COUNT; ++index)
            state->inventory_action_button_fields[index] =
                owner->api.class_get_field_from_name(
                    state->inventory_window_class, action_fields[index]);
    }
    if (state->item_maker_window_class) {
        static const char *const category_fields[
            DFU_UI_SNAP_INVENTORY_CATEGORY_COUNT] = {
                "weaponsAndArmorButton",
                "magicItemsButton",
                "clothingAndMiscButton",
                "ingredientsButton",
            };

        state->item_maker_selected_tab_field =
            owner->api.class_get_field_from_name(
                state->item_maker_window_class, "selectedTabPage");
        state->item_maker_select_tab_method =
            owner->api.class_get_method_from_name(
                state->item_maker_window_class, "SelectTabPage", 1);
        state->item_maker_item_scroller_field =
            owner->api.class_get_field_from_name(
                state->item_maker_window_class, "itemsListScroller");
        for (size_t index = 0;
             index < DFU_UI_SNAP_INVENTORY_CATEGORY_COUNT; ++index)
            state->item_maker_category_button_fields[index] =
                owner->api.class_get_field_from_name(
                    state->item_maker_window_class, category_fields[index]);
    }
    state->trade_window_class = owner->api.class_from_name(
        owner->image, "DaggerfallWorkshop.Game.UserInterfaceWindows",
        "DaggerfallTradeWindow");
    state->trade_window_mode_method = state->trade_window_class
        ? owner->api.class_get_method_from_name(
              state->trade_window_class, "get_WindowMode", 0)
        : NULL;
    state->trade_select_button_field = state->trade_window_class
        ? owner->api.class_get_field_from_name(state->trade_window_class,
                                               "selectButton")
        : NULL;
    state->trade_steal_button_field = state->trade_window_class
        ? owner->api.class_get_field_from_name(state->trade_window_class,
                                               "stealButton")
        : NULL;
    state->trade_mode_action_button_field = state->trade_window_class
        ? owner->api.class_get_field_from_name(state->trade_window_class,
                                               "modeActionButton")
        : NULL;
    state->trade_clear_button_field = state->trade_window_class
        ? owner->api.class_get_field_from_name(state->trade_window_class,
                                               "clearButton")
        : NULL;
    state->npc_choice_window_classes[
        DFU_UI_SNAP_NPC_CHOICE_MERCHANT_SERVICE] = owner->api.class_from_name(
        owner->image, "DaggerfallWorkshop.Game.UserInterfaceWindows",
        "DaggerfallMerchantServicePopupWindow");
    state->npc_choice_window_classes[
        DFU_UI_SNAP_NPC_CHOICE_MERCHANT_REPAIR] = owner->api.class_from_name(
        owner->image, "DaggerfallWorkshop.Game.UserInterfaceWindows",
        "DaggerfallMerchantRepairPopupWindow");
    state->npc_choice_window_classes[DFU_UI_SNAP_NPC_CHOICE_TAVERN] =
        owner->api.class_from_name(
            owner->image, "DaggerfallWorkshop.Game.UserInterfaceWindows",
            "DaggerfallTavernWindow");
    state->npc_choice_window_classes[
        DFU_UI_SNAP_NPC_CHOICE_GUILD_SERVICE] = owner->api.class_from_name(
        owner->image, "DaggerfallWorkshop.Game.UserInterfaceWindows",
        "DaggerfallGuildServicePopupWindow");
    state->npc_choice_window_classes[DFU_UI_SNAP_NPC_CHOICE_WITCHES] =
        owner->api.class_from_name(
            owner->image, "DaggerfallWorkshop.Game.UserInterfaceWindows",
            "DaggerfallWitchesCovenPopupWindow");
    for (size_t index = 0; index < DFU_UI_SNAP_NPC_CHOICE_OWNER_COUNT;
         ++index) {
        state->npc_choice_talk_button_fields[index] =
            state->npc_choice_window_classes[index]
                ? owner->api.class_get_field_from_name(
                      state->npc_choice_window_classes[index], "talkButton")
                : NULL;
    }
    state->tavern_window_class = state->npc_choice_window_classes[
        DFU_UI_SNAP_NPC_CHOICE_TAVERN];
    state->tavern_room_button_field = state->tavern_window_class
        ? owner->api.class_get_field_from_name(state->tavern_window_class,
                                               "roomButton")
        : NULL;
    state->tavern_food_button_field = state->tavern_window_class
        ? owner->api.class_get_field_from_name(state->tavern_window_class,
                                               "foodButton")
        : NULL;
#if !DFU_UI_SNAP_PHASE45_STANDARD_LIST_RUNTIME || \
    DFU_UI_SNAP_PHASE45_STANDARD_LIST_RUNTIME == 2 || \
    DFU_UI_SNAP_PHASE45_STANDARD_LIST_RUNTIME == 3
    /* Candidate A, Candidate B, and Candidate C retain the exact 
     * FOOD contract. Candidates B/C do not use these cached handles to
     * admit their generic standard-list path; that admission still occurs
     * only on an explicit input edge. */
    state->list_picker_window_class = owner->api.class_from_name(
        owner->image, "DaggerfallWorkshop.Game.UserInterfaceWindows",
        "DaggerfallListPickerWindow");
    state->list_picker_listbox_field = state->list_picker_window_class
        ? owner->api.class_get_field_from_name(state->list_picker_window_class,
                                               "listBox")
        : NULL;
    state->popup_previous_window_method = state->list_picker_window_class
        ? owner->api.class_get_method_from_name(
              state->list_picker_window_class, "get_PreviousWindow", 0)
        : NULL;
#endif
    state->component_tag_method = state->component_class
        ? owner->api.class_get_method_from_name(state->component_class,
                                                 "get_Tag", 0)
        : NULL;
    state->component_trigger_mouse_click_method = state->component_class
        ? owner->api.class_get_method_from_name(
              state->component_class, "TriggerMouseClick", 0)
        : NULL;
    snap_resolve_wizard_handles(state, owner, ui_namespace);
    state->automap_move_forward_method = state->automap_window_class
        ? owner->api.class_get_method_from_name(
              state->automap_window_class, "ActionMoveForward", 0)
        : NULL;
    state->automap_move_backward_method = state->automap_window_class
        ? owner->api.class_get_method_from_name(
              state->automap_window_class, "ActionMoveBackward", 0)
        : NULL;
    state->automap_move_left_method = state->automap_window_class
        ? owner->api.class_get_method_from_name(
              state->automap_window_class, "ActionMoveLeft", 0)
        : NULL;
    state->automap_move_right_method = state->automap_window_class
        ? owner->api.class_get_method_from_name(
              state->automap_window_class, "ActionMoveRight", 0)
        : NULL;
    state->automap_rotate_left_method = state->automap_window_class
        ? owner->api.class_get_method_from_name(
              state->automap_window_class, "ActionRotateLeft", 0)
        : NULL;
    state->automap_rotate_right_method = state->automap_window_class
        ? owner->api.class_get_method_from_name(
              state->automap_window_class, "ActionRotateRight", 0)
        : NULL;
    state->automap_zoom_in_method = state->automap_window_class
        ? owner->api.class_get_method_from_name(
              state->automap_window_class, "ActionZoomIn", 1)
        : NULL;
    state->automap_zoom_out_method = state->automap_window_class
        ? owner->api.class_get_method_from_name(
              state->automap_window_class, "ActionZoomOut", 1)
        : NULL;
    state->automap_exterior_move_forward_method =
        state->automap_exterior_window_class
            ? owner->api.class_get_method_from_name(
                  state->automap_exterior_window_class,
                  "ActionMoveForward", 0)
            : NULL;
    state->automap_exterior_move_backward_method =
        state->automap_exterior_window_class
            ? owner->api.class_get_method_from_name(
                  state->automap_exterior_window_class,
                  "ActionMoveBackward", 0)
            : NULL;
    state->automap_exterior_move_left_method =
        state->automap_exterior_window_class
            ? owner->api.class_get_method_from_name(
                  state->automap_exterior_window_class, "ActionMoveLeft", 0)
            : NULL;
    state->automap_exterior_move_right_method =
        state->automap_exterior_window_class
            ? owner->api.class_get_method_from_name(
                  state->automap_exterior_window_class,
                  "ActionMoveRight", 0)
            : NULL;
    state->automap_exterior_rotate_left_method =
        state->automap_exterior_window_class
            ? owner->api.class_get_method_from_name(
                  state->automap_exterior_window_class,
                  "ActionRotateLeft", 0)
            : NULL;
    state->automap_exterior_rotate_right_method =
        state->automap_exterior_window_class
            ? owner->api.class_get_method_from_name(
                  state->automap_exterior_window_class,
                  "ActionRotateRight", 0)
            : NULL;
    /* The exterior upstairs/downstairs buttons are the authentic held zoom
     * controls.  Their Update path supplies Time.unscaledDeltaTime before
     * reaching ActionZoom, so keep both callbacks parameterless here. */
    state->automap_exterior_zoom_in_method =
        state->automap_exterior_window_class
            ? owner->api.class_get_method_from_name(
                  state->automap_exterior_window_class,
                  "ActionMoveUpstairs", 0)
            : NULL;
    state->automap_exterior_zoom_out_method =
        state->automap_exterior_window_class
            ? owner->api.class_get_method_from_name(
                  state->automap_exterior_window_class,
                  "ActionMoveDownstairs", 0)
            : NULL;
    state->automap_close_window_method = owner->window_class
        ? owner->api.class_get_method_from_name(owner->window_class,
                                                 "CloseWindow", 0)
        : NULL;
    state->travel_map_zoom_field = state->travel_map_window_class
        ? owner->api.class_get_field_from_name(state->travel_map_window_class,
                                               "zoom")
        : NULL;
    state->travel_map_selected_region_field = state->travel_map_window_class
        ? owner->api.class_get_field_from_name(
              state->travel_map_window_class, "selectedRegion")
        : NULL;
    state->travel_map_index_field = state->travel_map_window_class
        ? owner->api.class_get_field_from_name(state->travel_map_window_class,
                                               "mapIndex")
        : NULL;
    state->travel_filter_dungeons_field = state->travel_map_window_class
        ? owner->api.class_get_field_from_name(
              state->travel_map_window_class, "filterDungeons")
        : NULL;
    state->travel_filter_temples_field = state->travel_map_window_class
        ? owner->api.class_get_field_from_name(
              state->travel_map_window_class, "filterTemples")
        : NULL;
    state->travel_filter_homes_field = state->travel_map_window_class
        ? owner->api.class_get_field_from_name(state->travel_map_window_class,
                                               "filterHomes")
        : NULL;
    state->travel_filter_towns_field = state->travel_map_window_class
        ? owner->api.class_get_field_from_name(state->travel_map_window_class,
                                               "filterTowns")
        : NULL;
    state->travel_identifying_field = state->travel_map_window_class
        ? owner->api.class_get_field_from_name(state->travel_map_window_class,
                                               "identifying")
        : NULL;
    state->travel_finding_location_field = state->travel_map_window_class
        ? owner->api.class_get_field_from_name(
              state->travel_map_window_class, "findingLocation")
        : NULL;
    state->travel_zoom_offset_field = state->travel_map_window_class
        ? owner->api.class_get_field_from_name(state->travel_map_window_class,
                                               "zoomOffset")
        : NULL;
    state->travel_zoomfactor_field = state->travel_map_window_class
        ? owner->api.class_get_field_from_name(state->travel_map_window_class,
                                               "zoomfactor")
        : NULL;
    state->travel_reveal_field = state->travel_map_window_class
        ? owner->api.class_get_field_from_name(
              state->travel_map_window_class, "revealUndiscoveredLocations")
        : NULL;
    state->game_manager_class = owner->api.class_from_name(
        owner->image, "DaggerfallWorkshop.Game", "GameManager");
    state->game_manager_instance_method = state->game_manager_class
        ? owner->api.class_get_method_from_name(state->game_manager_class,
                                                "get_Instance", 0)
        : NULL;
    state->game_manager_player_gps_method = state->game_manager_class
        ? owner->api.class_get_method_from_name(state->game_manager_class,
                                                "get_PlayerGPS", 0)
        : NULL;
    state->player_gps_class = owner->api.class_from_name(
        owner->image, "DaggerfallWorkshop", "PlayerGPS");
    state->player_gps_has_discovered_method = state->player_gps_class
        ? owner->api.class_get_method_from_name(state->player_gps_class,
                                                "HasDiscoveredLocation", 1)
        : NULL;
    state->fast_travel_begin_method = state->fast_travel_popup_class
        ? owner->api.class_get_method_from_name(
              state->fast_travel_popup_class,
              "BeginButtonOnClickHandler", 2)
        : NULL;
    input_class = owner->input_manager_class;
    state->cursor_position_field = input_class
        ? owner->api.class_get_field_from_name(input_class,
                                                "controllerCursorPosition")
        : NULL;
    state->cursor_rect_field = input_class
        ? owner->api.class_get_field_from_name(input_class,
                                                "controllerCursorRect")
        : NULL;
    state->cursor_width_field = input_class
        ? owner->api.class_get_field_from_name(input_class,
                                                "controllerCursorWidth")
        : NULL;
    state->cursor_height_field = input_class
        ? owner->api.class_get_field_from_name(input_class,
                                                "controllerCursorHeight")
        : NULL;
    state->cursor_using_controller_field = input_class
        ? owner->api.class_get_field_from_name(input_class,
                                                "usingControllerCursor")
        : NULL;
    state->cursor_visible_field = input_class
        ? owner->api.class_get_field_from_name(input_class, "cursorVisible")
        : NULL;
    /* Optional channel for the new managed field.  Never add it to the
     * mandatory block below: an older payload must keep the stock behaviour. */
    state->cursor_grant_field = input_class
        ? owner->api.class_get_field_from_name(input_class,
                                                "cursorPointerGrant")
        : NULL;
    state->cursor_grant_offset_valid = 0;
    if (!state->panel_class || !state->button_class ||
        !state->component_class ||
        !state->collection_class || !state->parent_panel_method ||
        !state->window_enabled_method || !state->panel_components_method ||
        !state->collection_count_method || !state->collection_item_method ||
        !state->component_enabled_method ||
        !state->component_rectangle_method || !input_class ||
        !owner->api.field_get_value ||
        !owner->input_manager_instance_method || !owner->using_controller_method ||
        !owner->mouse_position_method || !state->cursor_position_field ||
        !state->cursor_rect_field || !state->cursor_width_field ||
        !state->cursor_height_field || !state->cursor_using_controller_field ||
        !state->cursor_visible_field)
        return 0;
    if (!snap_offset(owner->api.field_get_offset(state->cursor_position_field),
                     &state->cursor_position_offset) ||
        !snap_offset(owner->api.field_get_offset(state->cursor_rect_field),
                     &state->cursor_rect_offset) ||
        !snap_offset(owner->api.field_get_offset(state->cursor_width_field),
                     &state->cursor_width_offset) ||
        !snap_offset(owner->api.field_get_offset(state->cursor_height_field),
                     &state->cursor_height_offset) ||
        !snap_offset(owner->api.field_get_offset(
                         state->cursor_using_controller_field),
                     &state->cursor_using_controller_offset) ||
        !snap_offset(owner->api.field_get_offset(state->cursor_visible_field),
                     &state->cursor_visible_offset))
        return 0;
    state->cursor_offsets_valid = 1;
    state->cursor_visible_offset_valid = 1;
    if (state->cursor_grant_field &&
        snap_offset(owner->api.field_get_offset(state->cursor_grant_field),
                    &state->cursor_grant_offset))
        state->cursor_grant_offset_valid = 1;
    if (state->component_mouse_over_field &&
        state->component_left_mouse_was_held_down_field &&
        snap_offset(owner->api.field_get_offset(
                        state->component_mouse_over_field),
                    &state->component_mouse_over_offset) &&
        snap_offset(owner->api.field_get_offset(
                        state->component_left_mouse_was_held_down_field),
                    &state->component_left_mouse_was_held_down_offset))
        state->component_pointer_state_offsets_valid = 1;
    if (state->listbox_highlighted_index_field &&
        snap_offset(owner->api.field_get_offset(
                        state->listbox_highlighted_index_field),
                    &state->listbox_highlighted_index_offset))
        state->listbox_highlighted_index_offset_valid = 1;
    state->configured = 1;
    return 1;
}

static int snap_active_window(
    dfu_ui_snap *state, const dfu_osk_ui_pointer_contract *contract,
    void **window, void **panel, dfu_ui_snap_rect *usable, int *active)
{
    dfu_osk *owner;
    void *dfu_instance = NULL;
    void *ui_manager = NULL;
    int ok;
    int enabled = 0;
    dfu_ui_snap_rect screen;
    dfu_ui_snap_rect root;

    if (!state || !state->owner || !contract || !window || !panel ||
        !usable || !active)
        return 0;
    *window = NULL;
    *panel = NULL;
    *active = 0;
    owner = state->owner;
    if (dfu_osk_is_visible(owner) || !snap_resolve(state))
        return 0;
    if (!owner->api.field_static_get_value || !owner->api.field_get_value)
        return 0;
    owner->api.field_static_get_value(owner->dfu_instance_field,
                                      &dfu_instance);
    if (!dfu_instance)
        return 0;
    owner->api.field_get_value(dfu_instance, owner->dfu_ui_manager_field,
                               &ui_manager);
    if (!ui_manager)
        return 0;
    *window = snap_invoke(owner, owner->top_window_method, ui_manager, NULL,
                          &ok);
    if (!ok || !*window)
        return 0;
    if (!snap_read_bool(owner, state->window_enabled_method, *window,
                        &enabled) || !enabled)
        return 0;
    *panel = snap_invoke(owner, state->parent_panel_method, *window, NULL,
                         &ok);
    if (!ok || !*panel)
        return 0;
    if (!snap_read_bool(owner, state->component_enabled_method, *panel,
                        &enabled) || !enabled ||
        !snap_read_rect(owner, state->component_rectangle_method, *panel,
                        &root))
        return 0;
    screen.x = 0.0f;
    screen.y = 0.0f;
    screen.width = (float)contract->surface_width;
    screen.height = (float)contract->surface_height;
    if (!dfu_ui_snap_filter_rect(&root, 1, 1, &screen, usable))
        return 0;
    *active = 1;
    return 1;
}

static int snap_character_window_is(const dfu_ui_snap *state, void *window)
{
    return state && window && state->character_sheet_window_class &&
           state->owner && state->owner->api.object_get_class &&
           state->owner->api.object_get_class(window) ==
               state->character_sheet_window_class;
}

static int snap_character_read_window_count(dfu_ui_snap *state, int *count)
{
    void *dfu_instance = NULL;
    void *ui_manager = NULL;

    if (!state || !count || !state->owner ||
        !state->owner->window_count_method ||
        !state->owner->dfu_instance_field ||
        !state->owner->dfu_ui_manager_field ||
        !state->owner->api.field_static_get_value ||
        !state->owner->api.field_get_value)
        return 0;
    state->owner->api.field_static_get_value(
        state->owner->dfu_instance_field, &dfu_instance);
    if (!dfu_instance)
        return 0;
    state->owner->api.field_get_value(
        dfu_instance, state->owner->dfu_ui_manager_field, &ui_manager);
    if (!ui_manager ||
        !snap_read_i32(state->owner, state->owner->window_count_method,
                       ui_manager, count) || *count < 0)
        return 0;
    return 1;
}

static void snap_character_forget_selection(dfu_ui_snap *state)
{
    if (!state)
        return;
    state->character_sheet_selected_identity = 0;
    state->character_sheet_selection_valid = 0;
}

static void snap_character_forget_session(dfu_ui_snap *state)
{
    if (!state)
        return;
    snap_character_forget_selection(state);
    state->character_sheet_window = NULL;
    state->character_sheet_session_active = 0;
    state->character_sheet_session_window_count = 0;
    state->character_sheet_session_window_count_valid = 0;
    state->character_sheet_child_active = 0;
    state->character_sheet_return_pending = 0;
    state->character_sheet_return_blocked_mask = 0;
}

static void snap_character_begin_session(dfu_ui_snap *state, void *window)
{
    int window_count;

    if (!state || !window)
        return;
    snap_character_forget_session(state);
    state->character_sheet_window = window;
    state->character_sheet_session_active = 1;
    if (snap_character_read_window_count(state, &window_count)) {
        state->character_sheet_session_window_count = window_count;
        state->character_sheet_session_window_count_valid = 1;
    }
}

static void snap_character_remember_selection(dfu_ui_snap *state,
                                              void *window)
{
    if (!state || !window || !snap_character_window_is(state, window) ||
        state->active_window != window || state->selected_identity == 0 ||
        /* The audited CharacterSheet owner exposes ordinary Buttons.  Do not
         * retain a raw row from a hypothetical rebuilt child ListBox. */
        state->selected_is_list_row)
        return;
    if (!state->character_sheet_session_active ||
        state->character_sheet_window != window)
        snap_character_begin_session(state, window);
    state->character_sheet_selected_identity = state->selected_identity;
    state->character_sheet_selection_valid = 1;
    state->character_sheet_return_pending = 0;
}

static void snap_character_mark_child(dfu_ui_snap *state)
{
    if (!state || !state->character_sheet_session_active ||
        !state->character_sheet_window)
        return;
    if (state->active_window == state->character_sheet_window) {
        snap_character_remember_selection(state,
                                          state->character_sheet_window);
        snap_exit_list_mode(state);
        snap_clear_selection(state);
        snap_stop_repeat(state);
    }
    state->character_sheet_child_active = 1;
    state->character_sheet_return_pending = 0;
}

static void snap_character_close_session(dfu_ui_snap *state)
{
    if (!state)
        return;
    if (state->active_window == state->character_sheet_window) {
        snap_exit_list_mode(state);
        snap_clear_selection(state);
        state->active_window = NULL;
        snap_stop_repeat(state);
    }
    snap_character_forget_session(state);
}

static void snap_character_observe_active_window(dfu_ui_snap *state,
                                                 void *window)
{
    int window_count;

    if (!state || !window || !state->character_sheet_window_class ||
        !state->owner || !state->owner->api.object_get_class)
        return;
    if (snap_character_window_is(state, window)) {
        if (!state->character_sheet_session_active ||
            state->character_sheet_window != window) {
            snap_character_begin_session(state, window);
        } else if (state->character_sheet_child_active) {
            state->character_sheet_child_active = 0;
            state->character_sheet_return_pending = 1;
        }
        return;
    }
    if (!state->character_sheet_session_active)
        return;
    if (snap_character_read_window_count(state, &window_count) &&
        state->character_sheet_session_window_count_valid) {
        if (window_count > state->character_sheet_session_window_count)
            snap_character_mark_child(state);
        else
            snap_character_close_session(state);
        return;
    }
    /* WindowCount is part of the proven UI pointer contract.  If an
     * unsupported owner build cannot provide it, preserve only the explicit
     * MessageBox/child state already observed and fail closed on an unknown
     * replacement rather than carrying a stale Button into a fresh screen. */
    if (state->modal_window == window || state->character_sheet_child_active ||
        (state->message_box_class && state->owner->api.object_get_class(
             window) == state->message_box_class &&
         state->active_window == state->character_sheet_window))
        snap_character_mark_child(state);
    else
        snap_character_close_session(state);
}

static int snap_character_restore_selection(dfu_ui_snap *state, void *window)
{
    if (!state || !window || !snap_character_window_is(state, window) ||
        !state->character_sheet_selection_valid ||
        state->character_sheet_selected_identity == 0)
        return 0;
    state->selected_identity = state->character_sheet_selected_identity;
    state->selected_listbox = NULL;
    state->selected_list_index = -1;
    state->selected_is_list_row = 0;
    state->list_mode = 0;
    return 1;
}

static int snap_component_is_button(dfu_ui_snap *state, void *component)
{
    void *klass;

    if (!state || !state->owner || !component || !state->button_class ||
        !state->owner->api.object_get_class)
        return 0;
    klass = state->owner->api.object_get_class(component);
    return klass == state->button_class;
}

static int snap_component_is_listbox(dfu_ui_snap *state, void *component)
{
    void *klass;

    if (!state || !state->owner || !component || !state->listbox_class ||
        !state->owner->api.object_get_class)
        return 0;
    klass = state->owner->api.object_get_class(component);
    return klass == state->listbox_class;
}

static int snap_component_is_checkbox(dfu_ui_snap *state, void *component)
{
    void *klass;

    if (!state || !state->owner || !component || !state->checkbox_class ||
        !state->owner->api.object_get_class)
        return 0;
    klass = state->owner->api.object_get_class(component);
    return klass == state->checkbox_class;
}

static int snap_component_is_slider(dfu_ui_snap *state, void *component)
{
    void *klass;

    if (!state || !state->owner || !component ||
        !state->horizontal_slider_class ||
        !state->owner->api.object_get_class)
        return 0;
    klass = state->owner->api.object_get_class(component);
    return klass == state->horizontal_slider_class;
}

/* The Setup Wizard and Advanced Settings windows are the only surfaces
 * allowed to admit Checkbox/HorizontalSlider targets into the generic
 * walker.  Exact class identity only; unresolved classes fail closed. */
static int snap_wizard_controls_window_is(dfu_ui_snap *state, void *window)
{
    void *klass;

    if (!state || !state->owner || !window ||
        !state->owner->api.object_get_class)
        return 0;
    klass = state->owner->api.object_get_class(window);
    if (!klass)
        return 0;
    return (state->setup_wizard_window_class &&
            klass == state->setup_wizard_window_class) ||
           (state->advanced_settings_window_class &&
            klass == state->advanced_settings_window_class);
}

static int snap_setup_wizard_window_is(dfu_ui_snap *state, void *window)
{
    if (!state || !state->owner || !window ||
        !state->setup_wizard_window_class ||
        !state->owner->api.object_get_class)
        return 0;
    return state->owner->api.object_get_class(window) ==
           state->setup_wizard_window_class;
}

/* A ListBox is admitted as a standard controller list only when the complete
 * common managed contract is available.  In particular, highlightedIndex is
 * pointer hover state and is therefore required for the controller/pointer
 * ownership boundary; it is never treated as the logical selection. */
static int snap_listbox_contract_ready(const dfu_ui_snap *state,
                                       void *listbox)
{
    if (!state || !state->owner || !listbox || !state->listbox_class ||
        !state->owner->api.object_get_class ||
        state->owner->api.object_get_class(listbox) != state->listbox_class ||
        !state->listbox_list_items_method ||
        !state->listbox_scroll_index_method ||
        !state->listbox_scroll_up_method ||
        !state->listbox_scroll_down_method ||
        !state->listbox_rows_displayed_method ||
        !state->listbox_row_spacing_method ||
        !state->listbox_font_method ||
        !state->listbox_selected_index_method ||
        !state->listbox_select_index_method ||
        !state->listbox_select_previous_method ||
        !state->listbox_select_next_method ||
        !state->listbox_use_selected_item_method ||
        !state->listbox_vertical_scroll_mode_field ||
        !state->listbox_highlighted_index_field ||
        !state->listbox_highlighted_index_offset_valid ||
        !state->component_rectangle_method || !state->component_size_method ||
        !state->component_scale_method)
        return 0;
    return 1;
}

static void *snap_object_method(dfu_osk *owner, void *object,
                                const char *name, int parameter_count)
{
    void *klass;

    if (!owner || !object || !name || !owner->api.object_get_class ||
        !owner->api.class_get_method_from_name)
        return NULL;
    klass = owner->api.object_get_class(object);
    return klass ? owner->api.class_get_method_from_name(
                         klass, name, parameter_count)
                 : NULL;
}

static void *snap_object_field(dfu_osk *owner, void *object, const char *name)
{
    void *klass;

    if (!owner || !object || !name || !owner->api.object_get_class ||
        !owner->api.class_get_field_from_name)
        return NULL;
    klass = owner->api.object_get_class(object);
    return klass ? owner->api.class_get_field_from_name(klass, name) : NULL;
}

static void snap_add_target(snap_walk *walk, uintptr_t identity,
                            const dfu_ui_snap_rect *rect,
                            const dfu_ui_snap_rect *usable, void *listbox,
                            int32_t list_index, int is_list_row)
{
    dfu_ui_snap_rect filtered;
    size_t target_index;

    if (!walk || !rect || !usable || identity == 0 ||
        walk->target_count >= DFU_UI_SNAP_MAX_TARGETS ||
        !dfu_ui_snap_filter_rect(rect, 1, 1, usable, &filtered))
        return;
    target_index = walk->target_count;
    walk->targets[target_index].identity = identity;
    walk->targets[target_index].rect = filtered;
    walk->targets[target_index].discovery_index = (unsigned)target_index;
    walk->metadata[target_index].listbox = listbox;
    walk->metadata[target_index].list_index = list_index;
    walk->metadata[target_index].is_list_row = is_list_row != 0;
    ++walk->target_count;
}

static void snap_collect_listbox(dfu_ui_snap *state, void *listbox,
                                 const dfu_ui_snap_rect *list_rect,
                                 const dfu_ui_snap_rect *usable,
                                 snap_walk *walk)
{
    dfu_osk *owner;
    dfu_ui_snap_rect visible_list;
    void *items;
    void *items_class;
    void *items_count_method;
    void *items_item_method;
    snap_vector2 size;
    int32_t count;
    int32_t scroll_index;
    int32_t rows_displayed;
    int32_t row_spacing;
    int32_t vertical_mode = 0;
    double content_y = 0.0;
    double entry_origin = 0.0;
    double pixel_scale_y = 0.0;
    int ok;

    if (!state || !state->owner || !listbox || !list_rect || !usable ||
        !walk || walk->overflow || !state->listbox_list_items_method ||
        !state->listbox_scroll_index_method ||
        !state->listbox_rows_displayed_method ||
        !state->listbox_row_spacing_method ||
        !state->listbox_vertical_scroll_mode_field ||
        !state->owner->api.object_get_class ||
        !state->owner->api.class_get_method_from_name)
        return;
    owner = state->owner;
    if (!dfu_ui_snap_filter_rect(list_rect, 1, 1, usable, &visible_list))
        return;

    if (!snap_read_i32(owner, state->listbox_scroll_index_method, listbox,
                       &scroll_index) ||
        !snap_read_i32(owner, state->listbox_rows_displayed_method, listbox,
                       &rows_displayed) ||
        !snap_read_i32(owner, state->listbox_row_spacing_method, listbox,
                       &row_spacing) ||
        rows_displayed <= 0)
        return;
    if (!snap_read_i32_field(owner, listbox,
                             state->listbox_vertical_scroll_mode_field,
                             &vertical_mode))
        return;
    if (vertical_mode != 0 && vertical_mode != 1)
        return;

    /* ListBox.Draw stacks rows in ListBox-local units for both scroll modes
     * and renders them through the live component transform.  Rectangle is
     * already the screen space used by the native cursor contract, so derive
     * the local->screen vertical factor once from the live viewport.  That
     * folds the device text scale (DFU_TEXT_SCALE) into every row step
     * instead of assuming GlyphHeight * Scale.y is a screen-space pitch. */
    if (!state->component_size_method ||
        !snap_read_vector2(owner, state->component_size_method, listbox,
                           &size) ||
        !isfinite(size.y) || size.y <= 0.0f ||
        !isfinite(list_rect->height) || list_rect->height <= 0.0f)
        return;
    pixel_scale_y = (double)list_rect->height / (double)size.y;
    if (!isfinite(pixel_scale_y) || pixel_scale_y <= 0.0)
        return;

    items = snap_invoke(owner, state->listbox_list_items_method, listbox,
                        NULL, &ok);
    if (!ok || !items)
        return;
    items_class = owner->api.object_get_class(items);
    if (!items_class)
        return;
    items_count_method = owner->api.class_get_method_from_name(
        items_class, "get_Count", 0);
    items_item_method = owner->api.class_get_method_from_name(
        items_class, "get_Item", 1);
    if (!items_count_method || !items_item_method ||
        !snap_read_i32(owner, items_count_method, items, &count))
        return;
    if (count < 0 || (uint32_t)count > DFU_UI_SNAP_MAX_COMPONENTS) {
        walk->overflow = 1;
        return;
    }

    for (int32_t index = 0; index < count; ++index) {
        void *parameters[1];
        void *item;
        void *item_enabled_method;
        void *item_text_label_field;
        void *label;
        void *label_text_height_method;
        void *label_num_lines_method;
        int enabled;
        int measured;
        int32_t text_height;
        int32_t num_lines;

        if (walk->visited >= DFU_UI_SNAP_MAX_COMPONENTS) {
            walk->overflow = 1;
            return;
        }
        ++walk->visited;
        parameters[0] = &index;
        item = snap_invoke(owner, items_item_method, items, parameters, &ok);
        measured = (ok && item) ? 1 : 0;
        if (measured) {
            item_enabled_method = snap_object_method(owner, item, "get_Enabled",
                                                     0);
            item_text_label_field = snap_object_field(owner, item, "textLabel");
            measured = item_enabled_method && item_text_label_field &&
                       owner->api.field_get_value &&
                       snap_read_bool(owner, item_enabled_method, item,
                                      &enabled);
        }
        if (measured) {
            label = NULL;
            owner->api.field_get_value(item, item_text_label_field, &label);
            measured = label != NULL;
        }
        if (measured) {
            label_text_height_method = snap_object_method(
                owner, label, "get_TextHeight", 0);
            label_num_lines_method = snap_object_method(
                owner, label, "get_NumTextLines", 0);
            measured = label_text_height_method && label_num_lines_method &&
                       snap_read_i32(owner, label_text_height_method, label,
                                     &text_height) &&
                       snap_read_i32(owner, label_num_lines_method, label,
                                     &num_lines) &&
                       text_height > 0 && num_lines > 0;
        }
        if (!measured) {
            /* Every row rect below is a cumulative offset over this list, so
             * a single unmeasurable row shifts all the rest and would place
             * the cursor on a row the owner is not drawing.  Fail the list
             * closed instead: the caller then keeps its generic path. */
            walk->listbox_invalid = 1;
            return;
        }

        if (vertical_mode == 0) {
            double row_top;
            double row_pitch;
            dfu_ui_snap_rect row_rect;

            /* Mirror the geometry ListBox.Draw and MouseMove use: from
             * ScrollIndex, each entry's own TextHeight plus RowSpacing,
             * converted into the list rectangle's screen space.  The owner's
             * EntryWise MouseClick (ListBox.cs:476) resolves rows from the
             * uniform GlyphHeight * Scale.y pitch instead, so these rects must
             * never be used as a synthetic click target: list activation goes
             * through UseSelectedItem() on purpose.  A wrapped item is left
             * out rather than placing a cursor on a row drawn elsewhere. */
            if (index == scroll_index)
                entry_origin = content_y;
            row_top = content_y - entry_origin;
            row_pitch = ((double)text_height + (double)row_spacing) *
                        pixel_scale_y;
            if (enabled && num_lines == 1 && index >= scroll_index &&
                index - scroll_index < rows_displayed && isfinite(row_top) &&
                isfinite(row_pitch) && row_pitch > 0.0) {
                row_rect.x = list_rect->x;
                row_rect.y = list_rect->y + (float)(row_top * pixel_scale_y);
                row_rect.width = list_rect->width;
                row_rect.height = (float)row_pitch;
                snap_add_target(walk, (uintptr_t)item, &row_rect,
                                &visible_list, listbox, index, 1);
            }
            content_y += (double)text_height;
            if (index + 1 < count)
                content_y += (double)row_spacing;
        } else {
            double next_y;
            double hit_start;
            double hit_end;
            double draw_start;
            double draw_end;
            dfu_ui_snap_rect row_rect;

            next_y = content_y + (double)text_height +
                      (double)row_spacing;
            hit_start = content_y - (double)scroll_index -
                        (double)row_spacing * 0.5;
            hit_end = next_y - (double)scroll_index -
                      (double)row_spacing * 0.5;
            draw_start = content_y - (double)scroll_index;
            draw_end = draw_start + (double)text_height;
            if (enabled && isfinite(hit_start) && isfinite(hit_end) &&
                hit_end > hit_start && draw_end > 0.0 &&
                draw_start < (double)size.y) {
                row_rect.x = list_rect->x;
                row_rect.y = list_rect->y + (float)(hit_start * pixel_scale_y);
                row_rect.width = list_rect->width;
                row_rect.height =
                    (float)((hit_end - hit_start) * pixel_scale_y);
                snap_add_target(walk, (uintptr_t)item, &row_rect,
                                &visible_list, listbox, index, 1);
            }
            content_y = next_y;
        }
    }
}

static void snap_collect_panel(dfu_ui_snap *state, void *panel,
                               const dfu_ui_snap_rect *usable, unsigned depth,
                               snap_walk *walk)
{
    dfu_osk *owner;
    void *components;
    int ok;
    int enabled;
    void *boxed_count;
    void *unboxed_count;
    int32_t count;

    if (!state || !state->owner || !panel || !usable || !walk ||
        depth > DFU_UI_SNAP_MAX_DEPTH || walk->overflow)
        return;
    if (walk->visited >= DFU_UI_SNAP_MAX_COMPONENTS) {
        walk->overflow = 1;
        return;
    }
    ++walk->visited;
    owner = state->owner;
    if (!snap_read_bool(owner, state->component_enabled_method, panel,
                        &enabled) || !enabled)
        return;
    components = snap_invoke(owner, state->panel_components_method, panel, NULL,
                             &ok);
    if (!ok || !components)
        return;
    boxed_count = snap_invoke(owner, state->collection_count_method, components,
                              NULL, &ok);
    if (!ok || !boxed_count || !owner->api.object_unbox)
        return;
    unboxed_count = owner->api.object_unbox(boxed_count);
    if (!unboxed_count)
        return;
    memcpy(&count, unboxed_count, sizeof(count));
    if (count < 0 || (uint32_t)count > DFU_UI_SNAP_MAX_COMPONENTS) {
        walk->overflow = 1;
        return;
    }
    for (int32_t index = 0; index < count; ++index) {
        void *parameters[1];
        void *component;
        dfu_ui_snap_rect rect;
        void *klass;
        void *child_method;

        if (walk->visited >= DFU_UI_SNAP_MAX_COMPONENTS) {
            walk->overflow = 1;
            return;
        }
        ++walk->visited;
        parameters[0] = &index;
        component = snap_invoke(owner, state->collection_item_method,
                                components, parameters, &ok);
        if (!ok || !component)
            continue;
        if (!snap_read_bool(owner, state->component_enabled_method, component,
                            &enabled) || !enabled)
            continue;
        if (snap_component_is_listbox(state, component)) {
            /* Count the live ListBox before geometry reflection.  A malformed
             * or temporarily rebuilding list must still make a multi-list
             * owner ineligible rather than disappearing and looking like a
             * safe single-list owner. */
            if (walk->listbox_count == 0)
                walk->first_listbox = component;
            ++walk->listbox_count;
            if (!snap_read_rect(owner, state->component_rectangle_method,
                                component, &rect)) {
                walk->listbox_invalid = 1;
                continue;
            }
        } else if (!snap_read_rect(owner, state->component_rectangle_method,
                                   component, &rect)) {
            continue;
        }
        if (snap_component_is_button(state, component) ||
            (walk->admit_controls &&
             (snap_component_is_checkbox(state, component) ||
              snap_component_is_slider(state, component))))
            snap_add_target(walk, (uintptr_t)component, &rect, usable, NULL,
                            -1, 0);
        else if (snap_component_is_listbox(state, component))
            snap_collect_listbox(state, component, &rect, usable, walk);
        if (!owner->api.object_get_class)
            continue;
        klass = owner->api.object_get_class(component);
        child_method = klass
            ? owner->api.class_get_method_from_name(klass, "get_Components", 0)
            : NULL;
        if (child_method)
            snap_collect_panel(state, component, usable, depth + 1u, walk);
        if (walk->overflow)
            return;
    }
}

/* Clear the pointer-owned fields on the complete live component tree.  The
 * owner BaseScreenComponent.Update() computes mouseOverComponent from
 * InputManager.MousePosition without consulting CursorVisible, so clearing
 * only the selected Button/ListBox leaves stale controller coordinates able
 * to create hover in another guest element.  ListBox.highlightedIndex is
 * cleared here as the same pointer-hover state; SelectedIndex is never
 * touched. */
static void snap_clear_pointer_tree(dfu_ui_snap *state, void *component,
                                    unsigned depth,
                                    snap_pointer_clear_walk *walk)
{
    dfu_osk *owner;
    void *components;
    void *klass;
    void *child_method;
    int enabled;
    int ok;
    int32_t count;

    if (!state || !state->owner || !component || !walk || walk->overflow ||
        depth > DFU_UI_SNAP_MAX_DEPTH)
        return;
    if (walk->visited >= DFU_UI_SNAP_MAX_COMPONENTS) {
        walk->overflow = 1;
        return;
    }
    ++walk->visited;
    owner = state->owner;
    if (!snap_read_bool(owner, state->component_enabled_method, component,
                        &enabled) || !enabled)
        return;
    (void)snap_clear_component_pointer_state(state, component);
    if (snap_component_is_listbox(state, component))
        (void)snap_clear_list_hover(state, component);
    if (!owner->api.object_get_class ||
        !owner->api.class_get_method_from_name)
        return;
    klass = owner->api.object_get_class(component);
    child_method = klass
        ? owner->api.class_get_method_from_name(klass, "get_Components", 0)
        : NULL;
    if (!child_method)
        return;
    components = snap_invoke(owner, child_method, component, NULL, &ok);
    if (!ok || !components || !state->collection_count_method ||
        !state->collection_item_method ||
        !snap_read_i32(owner, state->collection_count_method, components,
                       &count))
        return;
    if (count < 0 || (uint32_t)count > DFU_UI_SNAP_MAX_COMPONENTS) {
        walk->overflow = 1;
        return;
    }
    for (int32_t index = 0; index < count; ++index) {
        void *parameters[1];
        void *child;

        if (walk->visited >= DFU_UI_SNAP_MAX_COMPONENTS) {
            walk->overflow = 1;
            return;
        }
        parameters[0] = &index;
        child = snap_invoke(owner, state->collection_item_method, components,
                            parameters, &ok);
        if (!ok || !child)
            continue;
        snap_clear_pointer_tree(state, child, depth + 1u, walk);
        if (walk->overflow)
            return;
    }
}

static void snap_clear_modal_pointer_state(
    dfu_ui_snap *state, void *panel, const dfu_ui_snap_rect *usable)
{
    snap_pointer_clear_walk walk;
    struct timespec started;
    struct timespec finished;
    static unsigned int slow_reports;
    double elapsed_ms;

    (void)usable;
    if (!state || !panel)
        return;
    /* One walk per rendered frame: no Update runs between OnGUI events of the
     * same frame, so the first clear covers every draw of that frame.  Host
     * tests that never advance a frame boundary keep the per-call behaviour. */
    if (state->pointer_walk_generation != 0u) {
        if (state->pointer_walk_done_generation ==
                state->pointer_walk_generation &&
            state->pointer_walk_panel == panel)
            return;
        state->pointer_walk_panel = panel;
        state->pointer_walk_done_generation =
            state->pointer_walk_generation;
    }
    ++state->pointer_walk_runs;
    (void)clock_gettime(CLOCK_MONOTONIC, &started);
    memset(&walk, 0, sizeof(walk));
    snap_clear_pointer_tree(state, panel, 0, &walk);
    if (clock_gettime(CLOCK_MONOTONIC, &finished) == 0) {
        elapsed_ms = (double)(finished.tv_sec - started.tv_sec) * 1000.0 +
                     (double)(finished.tv_nsec - started.tv_nsec) / 1000000.0;
        /* Bounded receipt: the hover walk runs on every OnGUI while the
         * cursor is hidden, so its real cost decides whether it needs a gate.
         * Dormant unless a walk costs a millisecond or more. */
        if (elapsed_ms >= 1.0 && slow_reports < 32u) {
            char detail[96];
            ++slow_reports;
            (void)snprintf(detail, sizeof(detail),
                           "ms=%.2f visited=%u overflow=%d", elapsed_ms,
                           walk.visited, walk.overflow);
            dfu_diag_emit("ui-snap-pointer-walk", detail);
        }
    }
}

typedef struct snap_conversation_button_search {
    const char *name;
    void *required_class;
    unsigned visited;
    unsigned matches;
    void *result;
} snap_conversation_button_search;

static int snap_managed_string_equals_ascii(dfu_osk *owner, void *value,
                                            const char *expected)
{
    int32_t length;
    const uint16_t *characters;
    size_t expected_length;

    if (!owner || !value || !expected || !owner->api.string_length ||
        !owner->api.string_chars)
        return 0;
    length = owner->api.string_length(value);
    if (length < 0 || (size_t)length > 128u)
        return 0;
    expected_length = strlen(expected);
    if ((size_t)length != expected_length)
        return 0;
    characters = owner->api.string_chars(value);
    if (!characters)
        return 0;
    for (size_t index = 0; index < expected_length; ++index) {
        if (characters[index] != (uint16_t)(unsigned char)expected[index])
            return 0;
    }
    return 1;
}

static int snap_component_name_is(dfu_ui_snap *state, void *component,
                                  const char *expected)
{
    void *name;
    int ok;

    if (!state || !state->owner || !component || !expected ||
        !state->component_name_method)
        return 0;
    name = snap_invoke(state->owner, state->component_name_method, component,
                       NULL, &ok);
    return ok && snap_managed_string_equals_ascii(state->owner, name,
                                                   expected);
}

static void snap_find_conversation_buttons(
    dfu_ui_snap *state, void *panel, unsigned depth,
    snap_conversation_button_search *search)
{
    dfu_osk *owner;
    void *components;
    void *boxed_count;
    void *unboxed_count;
    int32_t count;
    int ok;

    if (!state || !state->owner || !panel || !search ||
        depth > DFU_UI_SNAP_MAX_DEPTH || search->visited >=
                                               DFU_UI_SNAP_MAX_COMPONENTS ||
        search->matches > 1u)
        return;
    owner = state->owner;
    ++search->visited;
    components = snap_invoke(owner, state->panel_components_method, panel,
                             NULL, &ok);
    if (!ok || !components)
        return;
    boxed_count = snap_invoke(owner, state->collection_count_method,
                              components, NULL, &ok);
    if (!ok || !boxed_count || !owner->api.object_unbox)
        return;
    unboxed_count = owner->api.object_unbox(boxed_count);
    if (!unboxed_count)
        return;
    memcpy(&count, unboxed_count, sizeof(count));
    if (count < 0 || (uint32_t)count > DFU_UI_SNAP_MAX_COMPONENTS)
        return;
    for (int32_t index = 0; index < count; ++index) {
        void *parameters[1];
        void *component;
        void *klass;
        void *child_method;
        int enabled;
        int match = 0;

        if (search->visited >= DFU_UI_SNAP_MAX_COMPONENTS ||
            search->matches > 1u)
            return;
        ++search->visited;
        parameters[0] = &index;
        component = snap_invoke(owner, state->collection_item_method,
                                components, parameters, &ok);
        if (!ok || !component ||
            !snap_read_bool(owner, state->component_enabled_method, component,
                            &enabled) || !enabled)
            continue;
        klass = owner->api.object_get_class
            ? owner->api.object_get_class(component)
            : NULL;
        if (klass == search->required_class && search->name)
            match = snap_component_name_is(state, component, search->name);
        if (match) {
            ++search->matches;
            search->result = component;
        }
        if (!owner->api.object_get_class)
            continue;
        child_method = klass
            ? owner->api.class_get_method_from_name(klass, "get_Components", 0)
            : NULL;
        if (child_method)
            snap_find_conversation_buttons(state, component, depth + 1u,
                                           search);
        if (search->matches > 1u)
            return;
    }
}

static void *snap_find_conversation_component(
    dfu_ui_snap *state, void *panel, const char *name, void *required_class)
{
    snap_conversation_button_search search;

    if (!state || !panel || !name || !required_class)
        return NULL;
    memset(&search, 0, sizeof(search));
    search.name = name;
    search.required_class = required_class;
    snap_find_conversation_buttons(state, panel, 0, &search);
    return search.matches == 1u ? search.result : NULL;
}

static void *snap_find_conversation_button(dfu_ui_snap *state, void *panel,
                                           const char *name)
{
    if (!state)
        return NULL;
    return snap_find_conversation_component(state, panel, name,
                                            state->button_class);
}

static void *snap_find_conversation_topic_listbox(dfu_ui_snap *state,
                                                  void *panel)
{
    if (!state)
        return NULL;
    return snap_find_conversation_component(
        state, panel, DFU_UI_SNAP_TALK_TOPIC_LIST_NAME, state->listbox_class);
}

static int snap_get_ui_pointer_contract(
    dfu_ui_snap *state, dfu_osk_ui_pointer_contract *contract)
{
    int surface_width;
    int surface_height;

    if (!state || !state->owner || !contract)
        return 0;
    if (dfu_osk_get_ui_pointer_contract(state->owner, contract))
        return 1;
    if (!dfu_osk_get_ui_surface_contract(state->owner, &surface_width,
                                         &surface_height))
        return 0;
    contract->x = (float)surface_width * 0.5f;
    contract->y = (float)surface_height * 0.5f;
    contract->surface_width = surface_width;
    contract->surface_height = surface_height;
    return 1;
}

static void snap_character_observe_window(dfu_ui_snap *state)
{
    dfu_osk_ui_pointer_contract contract;
    dfu_ui_snap_rect usable;
    void *window = NULL;
    void *panel = NULL;
    int active = 0;
    int window_count;

    if (!state || !state->controller_mode || !state->owner ||
        dfu_osk_is_visible(state->owner) ||
        !state->character_sheet_window_class ||
        !snap_get_ui_pointer_contract(state, &contract))
        return;
    if (!snap_active_window(state, &contract, &window, &panel, &usable,
                            &active) || !active || !window) {
        /* A transiently unavailable TopWindow must not keep a session alive
         * after the owner has already returned to gameplay.  Only the exact
         * proven WindowCount boundary can close it here; otherwise leave the
         * session untouched until the next reflectable owner frame. */
        if (state->character_sheet_session_active &&
            state->character_sheet_session_window_count_valid &&
            snap_character_read_window_count(state, &window_count) &&
            window_count <= state->character_sheet_session_window_count)
            snap_character_close_session(state);
        return;
    }
    snap_character_observe_active_window(state, window);
}

static int snap_automap_window(
    dfu_ui_snap *state, dfu_osk_ui_pointer_contract *contract,
    void **window, void **panel, dfu_ui_snap_rect *usable)
{
    int active;
    void *klass;

    if (!state || !contract || !window || !panel || !usable ||
        !state->owner || !state->owner->api.object_get_class ||
        !snap_resolve(state) ||
        !snap_get_ui_pointer_contract(state, contract) ||
        !snap_active_window(state, contract, window, panel, usable, &active) ||
        !*window || !active)
        return 0;
    klass = state->owner->api.object_get_class(*window);
    return klass && (klass == state->automap_window_class ||
                     klass == state->automap_exterior_window_class);
}

static int snap_automap_class_kind(const dfu_ui_snap *state, void *klass)
{
    if (!state || !klass)
        return SNAP_AUTOMAP_OWNER_NONE;
    if (klass == state->automap_window_class)
        return SNAP_AUTOMAP_OWNER_INTERIOR;
    if (klass == state->automap_exterior_window_class)
        return SNAP_AUTOMAP_OWNER_EXTERIOR;
    return SNAP_AUTOMAP_OWNER_NONE;
}

static int snap_automap_owner_kind(const dfu_ui_snap *state)
{
    if (!state || !state->automap_window || !state->owner ||
        !state->owner->api.object_get_class)
        return SNAP_AUTOMAP_OWNER_NONE;
    return snap_automap_class_kind(
        state, state->owner->api.object_get_class(state->automap_window));
}

static const char *snap_automap_owner_name(int owner_kind)
{
    switch (owner_kind) {
    case SNAP_AUTOMAP_OWNER_INTERIOR:
        return "DaggerfallAutomapWindow";
    case SNAP_AUTOMAP_OWNER_EXTERIOR:
        return "DaggerfallExteriorAutomapWindow";
    default:
        return "none";
    }
}

static unsigned snap_automap_resolved_method_count(
    const dfu_ui_snap *state, int owner_kind)
{
    unsigned count = 0u;

    if (!state)
        return 0u;
    if (owner_kind == SNAP_AUTOMAP_OWNER_INTERIOR) {
        count += state->automap_move_forward_method != NULL;
        count += state->automap_move_backward_method != NULL;
        count += state->automap_move_left_method != NULL;
        count += state->automap_move_right_method != NULL;
        count += state->automap_rotate_left_method != NULL;
        count += state->automap_rotate_right_method != NULL;
        count += state->automap_zoom_in_method != NULL;
        count += state->automap_zoom_out_method != NULL;
    } else if (owner_kind == SNAP_AUTOMAP_OWNER_EXTERIOR) {
        count += state->automap_exterior_move_forward_method != NULL;
        count += state->automap_exterior_move_backward_method != NULL;
        count += state->automap_exterior_move_left_method != NULL;
        count += state->automap_exterior_move_right_method != NULL;
        count += state->automap_exterior_rotate_left_method != NULL;
        count += state->automap_exterior_rotate_right_method != NULL;
        count += state->automap_exterior_zoom_in_method != NULL;
        count += state->automap_exterior_zoom_out_method != NULL;
    }
    count += state->automap_close_window_method != NULL;
    return count;
}

static void snap_diag_automap(dfu_ui_snap *state, const char *event,
                              unsigned axis, unsigned button,
                              unsigned action_mask, int invoked, float value)
{
    char detail[320];
    int owner_kind;

    if (!state || !event || !snap_diagnostics_enabled() ||
        state->diagnostics_count >= DFU_UI_SNAP_DIAGNOSTIC_MAX_EVENTS)
        return;
    owner_kind = snap_automap_owner_kind(state);
    ++state->diagnostics_count;
    (void)snprintf(
        detail, sizeof(detail),
        "event=%s owner=%s axis=%u button=%u action_mask=%u invoked=%d "
        "value=%.3f resolved=%u",
        event, snap_automap_owner_name(owner_kind), axis, button, action_mask,
        invoked, (double)value,
        snap_automap_resolved_method_count(state, owner_kind));
    dfu_diag_emit("ui-snap-automap", detail);
}

static int snap_automap_is_active(const dfu_ui_snap *state)
{
    return snap_automap_owner_kind(state) != SNAP_AUTOMAP_OWNER_NONE;
}

static void snap_automap_forget_window(dfu_ui_snap *state)
{
    if (!state)
        return;
    state->automap_window = NULL;
    state->automap_right_x = 0.0f;
    state->automap_right_y = 0.0f;
    state->automap_right_actions = SNAP_AUTOMAP_ACTION_NONE;
    state->automap_button_actions = SNAP_AUTOMAP_ACTION_NONE;
}

static void snap_automap_observe_window(dfu_ui_snap *state)
{
    dfu_osk_ui_pointer_contract contract;
    dfu_ui_snap_rect usable;
    void *window = NULL;
    void *panel = NULL;

    if (!state || !state->controller_mode || !state->owner ||
        dfu_osk_is_visible(state->owner) ||
        !snap_automap_window(state, &contract, &window, &panel, &usable)) {
        if (state && state->automap_window)
            snap_automap_forget_window(state);
        return;
    }
    (void)panel;
    (void)usable;
    if (state->automap_window == window)
        return;
    if (state->active_window != window) {
        state->active_window = window;
        snap_exit_list_mode(state);
        snap_clear_selection(state);
        snap_stop_repeat(state);
    }
    state->automap_window = window;
    state->automap_right_x = 0.0f;
    state->automap_right_y = 0.0f;
    state->automap_right_actions = SNAP_AUTOMAP_ACTION_NONE;
    state->automap_button_actions = SNAP_AUTOMAP_ACTION_NONE;
    /* A shoulder already held before Automap became TopWindow is not a new
     * Automap shortcut edge.  Keep its release fenced at this owner boundary. */
    state->automap_owned_mask |= state->automap_level_mask;
    snap_diag_automap(state, "owner", 0u, 0u, SNAP_AUTOMAP_ACTION_NONE, 0,
                      0.0f);
}

static unsigned snap_automap_axis_actions(const dfu_ui_snap *state)
{
    unsigned actions = SNAP_AUTOMAP_ACTION_NONE;

    if (!state || !isfinite(state->automap_right_x) ||
        !isfinite(state->automap_right_y))
        return actions;
    /* Unity's signed right-stick convention is negative Y for up.  Keep the
     * axes independent so a diagonal safely dispatches one authentic owner
     * action on each axis without turning the stick into a cursor. */
    if (state->automap_right_y <= -DFU_UI_SNAP_AUTOMAP_DEADZONE)
        actions |= SNAP_AUTOMAP_ACTION_MOVE_FORWARD;
    else if (state->automap_right_y >= DFU_UI_SNAP_AUTOMAP_DEADZONE)
        actions |= SNAP_AUTOMAP_ACTION_MOVE_BACKWARD;
    if (state->automap_right_x <= -DFU_UI_SNAP_AUTOMAP_DEADZONE)
        actions |= SNAP_AUTOMAP_ACTION_MOVE_LEFT;
    else if (state->automap_right_x >= DFU_UI_SNAP_AUTOMAP_DEADZONE)
        actions |= SNAP_AUTOMAP_ACTION_MOVE_RIGHT;
    return actions;
}

static void *snap_automap_method(const dfu_ui_snap *state, unsigned action)
{
    int owner_kind;

    if (!state)
        return NULL;
    owner_kind = snap_automap_owner_kind(state);
    if (owner_kind == SNAP_AUTOMAP_OWNER_EXTERIOR) {
        switch (action) {
        case SNAP_AUTOMAP_ACTION_MOVE_FORWARD:
            return state->automap_exterior_move_forward_method;
        case SNAP_AUTOMAP_ACTION_MOVE_BACKWARD:
            return state->automap_exterior_move_backward_method;
        case SNAP_AUTOMAP_ACTION_MOVE_LEFT:
            return state->automap_exterior_move_left_method;
        case SNAP_AUTOMAP_ACTION_MOVE_RIGHT:
            return state->automap_exterior_move_right_method;
        case SNAP_AUTOMAP_ACTION_ROTATE_LEFT:
            return state->automap_exterior_rotate_left_method;
        case SNAP_AUTOMAP_ACTION_ROTATE_RIGHT:
            return state->automap_exterior_rotate_right_method;
        case SNAP_AUTOMAP_ACTION_ZOOM_IN:
            return state->automap_exterior_zoom_in_method;
        case SNAP_AUTOMAP_ACTION_ZOOM_OUT:
            return state->automap_exterior_zoom_out_method;
        default:
            return NULL;
        }
    }
    if (owner_kind != SNAP_AUTOMAP_OWNER_INTERIOR)
        return NULL;
    switch (action) {
    case SNAP_AUTOMAP_ACTION_MOVE_FORWARD:
        return state->automap_move_forward_method;
    case SNAP_AUTOMAP_ACTION_MOVE_BACKWARD:
        return state->automap_move_backward_method;
    case SNAP_AUTOMAP_ACTION_MOVE_LEFT:
        return state->automap_move_left_method;
    case SNAP_AUTOMAP_ACTION_MOVE_RIGHT:
        return state->automap_move_right_method;
    case SNAP_AUTOMAP_ACTION_ROTATE_LEFT:
        return state->automap_rotate_left_method;
    case SNAP_AUTOMAP_ACTION_ROTATE_RIGHT:
        return state->automap_rotate_right_method;
    case SNAP_AUTOMAP_ACTION_ZOOM_IN:
        return state->automap_zoom_in_method;
    case SNAP_AUTOMAP_ACTION_ZOOM_OUT:
        return state->automap_zoom_out_method;
    default:
        return NULL;
    }
}

static int snap_automap_dispatch_action(dfu_ui_snap *state, unsigned action)
{
    void *method;
    int owner_kind;
    int ok;
    float zoom_step;
    void *parameters[1];

    if (!state || action == SNAP_AUTOMAP_ACTION_NONE)
        return 0;
    owner_kind = snap_automap_owner_kind(state);
    method = snap_automap_method(state, action);
    if (!method)
        return 0;
    if (action == SNAP_AUTOMAP_ACTION_ZOOM_IN ||
        action == SNAP_AUTOMAP_ACTION_ZOOM_OUT) {
        if (owner_kind == SNAP_AUTOMAP_OWNER_INTERIOR) {
            /* Interior has no held zoom Button callback.  Its panel scroll
             * action is the exact parameterized semantic boundary and uses
             * this pinned owner increment.  Dispatch it once per owner tick
             * while held; the exterior owner takes the per-frame path below. */
            zoom_step = DFU_UI_SNAP_AUTOMAP_ZOOM_STEP;
            parameters[0] = &zoom_step;
            (void)snap_invoke(state->owner, method, state->automap_window,
                              parameters, &ok);
        } else {
            /* Exterior's visible upstairs/downstairs controls reach
             * ActionMoveUpstairs/Downstairs, which own the
             * Time.unscaledDeltaTime-scaled ActionZoom call. */
            (void)snap_invoke(state->owner, method, state->automap_window,
                              NULL, &ok);
        }
    } else {
        (void)snap_invoke(state->owner, method, state->automap_window, NULL,
                          &ok);
    }
    snap_diag_automap(state, "invoke", 0u, 0u, action, ok,
                      action == SNAP_AUTOMAP_ACTION_ZOOM_IN ||
                              action == SNAP_AUTOMAP_ACTION_ZOOM_OUT
                          ? (owner_kind == SNAP_AUTOMAP_OWNER_INTERIOR
                                 ? DFU_UI_SNAP_AUTOMAP_ZOOM_STEP
                                 : 0.0f)
                          : 0.0f);
    return ok;
}

static int snap_automap_dispatch_actions(dfu_ui_snap *state,
                                          unsigned actions)
{
    int ok = 1;

    for (unsigned bit = 1u; bit <= SNAP_AUTOMAP_ACTION_ZOOM_OUT; bit <<= 1) {
        if ((actions & bit) != 0u &&
            !snap_automap_dispatch_action(state, bit))
            ok = 0;
    }
    return ok;
}

static unsigned snap_automap_button_action(unsigned button)
{
    switch (button) {
    case DFU_UI_SNAP_BUTTON_L1:
        return SNAP_AUTOMAP_ACTION_ROTATE_LEFT;
    case DFU_UI_SNAP_BUTTON_L2:
        return SNAP_AUTOMAP_ACTION_ROTATE_RIGHT;
    case DFU_UI_SNAP_BUTTON_R1:
        return SNAP_AUTOMAP_ACTION_ZOOM_IN;
    case DFU_UI_SNAP_BUTTON_R2:
        return SNAP_AUTOMAP_ACTION_ZOOM_OUT;
    default:
        return SNAP_AUTOMAP_ACTION_NONE;
    }
}

static void snap_automap_tick(dfu_ui_snap *state, uint64_t now_ns)
{
    unsigned desired;

    if (!state || !state->controller_mode || now_ns == 0)
        return;
    snap_automap_observe_window(state);
    if (!snap_automap_is_active(state))
        return;
    desired = state->automap_right_actions | state->automap_button_actions;
    if (desired == SNAP_AUTOMAP_ACTION_NONE)
        return;
    /* The managed owner invokes each held Automap action from Update().  The
     * native input poll is the frame-facing cadence for this route, so invoke
     * every active semantic action once per tick.  The owner callbacks retain
     * responsibility for Time.unscaledDeltaTime and all map math. */
    (void)snap_automap_dispatch_actions(state, desired);
}

int dfu_ui_snap_handle_automap_axis(dfu_ui_snap *state, unsigned axis,
                                    float normalized)
{
    if (!state || (axis != DFU_UI_SNAP_AXIS_RIGHT_X &&
                   axis != DFU_UI_SNAP_AXIS_RIGHT_Y))
        return 0;
    if (!state->controller_mode || !state->owner ||
        dfu_osk_is_visible(state->owner))
        return 0;
    snap_automap_observe_window(state);
    if (!snap_automap_is_active(state))
        return 0;
    if (!isfinite(normalized))
        normalized = 0.0f;
    if (axis == DFU_UI_SNAP_AXIS_RIGHT_X)
        state->automap_right_x = normalized;
    else
        state->automap_right_y = normalized;
    state->automap_right_actions = snap_automap_axis_actions(state);
    snap_diag_automap(state, "axis", axis, 0u, state->automap_right_actions,
                      0, normalized);
    return 1;
}

int dfu_ui_snap_handle_automap_button(dfu_ui_snap *state, unsigned button,
                                      int down)
{
    unsigned bit;
    unsigned action;
    int ok;

    if (!state || (button != DFU_UI_SNAP_BUTTON_B &&
                   snap_automap_button_action(button) ==
                       SNAP_AUTOMAP_ACTION_NONE))
        return 0;
    bit = 1u << button;
    snap_automap_observe_window(state);
    if ((state->automap_owned_mask & bit) != 0u) {
        if (!down) {
            state->automap_owned_mask &= ~bit;
            state->automap_level_mask &= ~bit;
            action = snap_automap_button_action(button);
            if (action != SNAP_AUTOMAP_ACTION_NONE)
                state->automap_button_actions &= ~action;
        }
        return 1;
    }
    if (!down) {
        state->automap_level_mask &= ~bit;
        return 0;
    }
    if ((state->automap_level_mask & bit) != 0u)
        return snap_automap_is_active(state);
    state->automap_level_mask |= bit;
    if (!snap_automap_is_active(state))
        return 0;
    state->automap_owned_mask |= bit;
    if (button == DFU_UI_SNAP_BUTTON_B) {
        /* CloseWindow is the same owner operation reached by the existing
         * ExitButton_OnMouseClick callback, without fabricating a pointer
         * click or a cursor location. */
        ok = 0;
        if (state->automap_close_window_method)
            (void)snap_invoke(state->owner,
                              state->automap_close_window_method,
                              state->automap_window, NULL, &ok);
        snap_diag_automap(state, "close", 0u, button,
                          SNAP_AUTOMAP_ACTION_NONE, ok, 0.0f);
        snap_automap_forget_window(state);
        return 1;
    }
    action = snap_automap_button_action(button);
    state->automap_button_actions |= action;
    return 1;
}

/* The NativePanel is the first ParentPanel component whose exact class
 * is Panel (Component[0] is the ParentPanel Outline). */
static void *snap_find_native_panel(dfu_ui_snap *state, void *panel)
{
    void *components;
    void *boxed_count;
    int32_t count = 0;
    int ok;

    if (!state || !state->owner || !panel ||
        !state->panel_components_method || !state->collection_count_method ||
        !state->collection_item_method || !state->panel_class ||
        !state->owner->api.object_get_class)
        return NULL;
    components = snap_invoke(state->owner, state->panel_components_method,
                             panel, NULL, &ok);
    if (!ok || !components)
        return NULL;
    boxed_count = snap_invoke(state->owner, state->collection_count_method,
                              components, NULL, &ok);
    if (!ok || !boxed_count || !state->owner->api.object_unbox)
        return NULL;
    {
        void *unboxed_count = state->owner->api.object_unbox(boxed_count);

        if (!unboxed_count)
            return NULL;
        memcpy(&count, unboxed_count, sizeof(count));
    }
    for (int32_t component_index = 0; component_index < count;
         ++component_index) {
        void *parameters[1] = { &component_index };
        void *candidate = snap_invoke(state->owner,
                                      state->collection_item_method,
                                      components, parameters, &ok);

        if (!ok || !candidate)
            break;
        if (state->owner->api.object_get_class(candidate) ==
            state->panel_class)
            return candidate;
    }
    return NULL;
}

static int snap_travel_map_window(
    dfu_ui_snap *state, dfu_osk_ui_pointer_contract *contract,
    void **window, void **panel, dfu_ui_snap_rect *usable)
{
    int active;
    void *klass;

    if (!state || !contract || !window || !panel || !usable ||
        !state->owner || !state->owner->api.object_get_class ||
        !snap_resolve(state) || !state->travel_map_window_class ||
        !state->travel_map_zoom_field ||
        !state->travel_map_selected_region_field ||
        !state->travel_map_index_field ||
        !snap_get_ui_pointer_contract(state, contract) ||
        !snap_active_window(state, contract, window, panel, usable, &active) ||
        !*window || !active)
        return 0;
    klass = state->owner->api.object_get_class(*window);
    return klass == state->travel_map_window_class;
}

static float snap_travel_map_axis_value(float normalized)
{
    if (!isfinite(normalized))
        return 0.0f;
    if (normalized < -1.0f)
        normalized = -1.0f;
    else if (normalized > 1.0f)
        normalized = 1.0f;
    if (fabsf(normalized) < DFU_UI_SNAP_TRAVEL_MAP_DEADZONE)
        return 0.0f;
    return normalized;
}

static void snap_travel_map_clear_right(dfu_ui_snap *state)
{
    if (!state)
        return;
    state->travel_map_right_x = 0.0f;
    state->travel_map_right_y = 0.0f;
    state->travel_map_right_neutral_mask = 0u;
}

static void snap_travel_map_forget_window(dfu_ui_snap *state)
{
    if (!state)
        return;
    state->travel_map_window = NULL;
    state->travel_map_zoomed = 0;
    state->travel_map_selected_region = -1;
    state->travel_map_index = -1;
    state->travel_map_current_region = -1;
    state->travel_map_parked_valid = 0;
    state->travel_region_current_pixel_id = -1;
    state->travel_region_parked_region = -1;
    state->travel_region_parked_map_index = -1;
    state->travel_region_parked_valid = 0;
    snap_travel_map_clear_right(state);
    state->travel_map_right_fenced = 0;
}

static void snap_travel_map_observe_window(dfu_ui_snap *state)
{
    dfu_osk_ui_pointer_contract contract;
    dfu_ui_snap_rect usable;
    void *window = NULL;
    void *panel = NULL;
    int zoom = 0;
    int32_t selected_region = -1;
    int32_t map_index = -1;
    int zoomed;

    if (!state || !state->controller_mode || !state->owner ||
        dfu_osk_is_visible(state->owner) ||
        !snap_travel_map_window(state, &contract, &window, &panel, &usable)) {
        if (state && state->travel_map_window)
            snap_travel_map_forget_window(state);
        return;
    }
    (void)panel;
    (void)usable;
    if (!snap_read_bool_field(state->owner, window,
                             state->travel_map_zoom_field, &zoom) ||
        !snap_read_i32_field(state->owner, window,
                             state->travel_map_selected_region_field,
                             &selected_region) ||
        !snap_read_i32_field(state->owner, window,
                             state->travel_map_index_field, &map_index)) {
        snap_travel_map_forget_window(state);
        return;
    }
    zoomed = zoom != 0 && selected_region >= 0;
    if (state->travel_map_window != window) {
        if (state->active_window != window) {
            state->active_window = window;
            snap_exit_list_mode(state);
            snap_clear_selection(state);
            snap_stop_repeat(state);
        }
        state->travel_map_window = window;
        state->travel_map_zoomed = zoomed;
        state->travel_map_selected_region = selected_region;
        state->travel_map_index = map_index;
        snap_travel_map_clear_right(state);
        /* A right stick held before zoom entry is not a new map-pan gesture. */
        state->travel_map_right_fenced = zoomed;
        return;
    }
    if (state->travel_map_zoomed != zoomed) {
        snap_travel_map_clear_right(state);
        state->travel_map_right_fenced = zoomed;
    } else if (zoomed &&
               (state->travel_map_selected_region != selected_region ||
                state->travel_map_index != map_index)) {
        /* ArrowButtonClickHandler changes mapIndex without clearing the
         * owner's zoom bool.  Require a fresh neutral sample before the same
         * held right stick can pan the newly displayed map. */
        snap_travel_map_clear_right(state);
        state->travel_map_right_fenced = 1;
    } else if (!zoomed) {
        snap_travel_map_clear_right(state);
        state->travel_map_right_fenced = 0;
    }
    state->travel_map_zoomed = zoomed;
    state->travel_map_selected_region = selected_region;
    state->travel_map_index = map_index;
}

/* Identify the TravelMap I'M AT / FIND button in a fresh walk by its
 * NativePanel-local centre: find (25.5,180.5), at (25.5,191.5) in the
 * 320x200 panel.  Exactly one match is required. */
static int snap_travelmap_target_button(dfu_ui_snap *state, void *panel,
                                        const dfu_ui_snap_rect *usable,
                                        int find, void **button_out)
{
    dfu_ui_snap_rect native_rect;
    void *native_panel;
    snap_walk walk;
    float scale_x;
    float scale_y;
    float want_cx;
    float want_cy;
    int matches = 0;

    if (!state || !panel || !usable || !button_out ||
        !state->component_rectangle_method)
        return 0;
    *button_out = NULL;
    native_panel = snap_find_native_panel(state, panel);
    if (!native_panel ||
        !snap_read_rect(state->owner, state->component_rectangle_method,
                        native_panel, &native_rect) ||
        native_rect.width <= 0.0f || native_rect.height <= 0.0f)
        return 0;
    scale_x = native_rect.width / 320.0f;
    scale_y = native_rect.height / 200.0f;
    want_cx = native_rect.x + 25.5f * scale_x;
    want_cy = native_rect.y + (find ? 180.5f : 191.5f) * scale_y;
    memset(&walk, 0, sizeof(walk));
    snap_collect_panel(state, panel, usable, 0, &walk);
    if (walk.overflow)
        return 0;
    for (size_t index = 0; index < walk.target_count; ++index) {
        const dfu_ui_snap_rect *rect = &walk.targets[index].rect;

        if (fabsf(rect->x + rect->width * 0.5f - want_cx) <=
                3.0f * scale_x &&
            fabsf(rect->y + rect->height * 0.5f - want_cy) <=
                3.0f * scale_y &&
            rect->width >= 39.0f * scale_x &&
            rect->width <= 51.0f * scale_x &&
            rect->height <= 13.0f * scale_y) {
            *button_out = (void *)(uintptr_t)walk.targets[index].identity;
            ++matches;
        }
    }
    return matches == 1;
}

/* Physical X activates I'M AT and physical Start activates FIND while
 * the Travel Map is topmost (both world and region states).  Owned
 * before dispatch so the press is consumed fail-closed: Start must
 * never fall through to the guest Escape/back-close path, and the
 * FIND popup's OSK keeps the button while visible (graphics OSK gate
 * runs upstream).  A disabled FIND (world view) is a consumed no-op. */
int dfu_ui_snap_handle_travelmap_button(dfu_ui_snap *state, unsigned button,
                                        int down)
{
    unsigned bit;
    dfu_osk_ui_pointer_contract contract;
    dfu_ui_snap_rect usable;
    void *window = NULL;
    void *panel = NULL;
    void *target = NULL;
    int find;
    int ok;

    if (!state || (button != DFU_UI_SNAP_BUTTON_X &&
                   button != DFU_UI_SNAP_BUTTON_START))
        return 0;
    bit = 1u << button;
    if ((state->travelmap_button_owned_mask & bit) != 0u) {
        if (!down) {
            state->travelmap_button_owned_mask &= ~bit;
            state->travelmap_button_level_mask &= ~bit;
        }
        return 1;
    }
    if (!down) {
        state->travelmap_button_level_mask &= ~bit;
        return 0;
    }
    if (!state->controller_mode || !state->owner ||
        dfu_osk_is_visible(state->owner) || !snap_resolve(state))
        return 0;
    snap_travel_map_observe_window(state);
    if ((state->travelmap_button_level_mask & bit) != 0u)
        return state->travel_map_window != NULL;
    state->travelmap_button_level_mask |= bit;
    if (!state->travel_map_window)
        return 0;
    if (!snap_travel_map_window(state, &contract, &window, &panel,
                                &usable) ||
        window != state->travel_map_window)
        return 0;
    state->travelmap_button_owned_mask |= bit;
    find = button == DFU_UI_SNAP_BUTTON_START;
    if (state->component_trigger_mouse_click_method &&
        snap_travelmap_target_button(state, panel, &usable, find,
                                     &target) &&
        target && snap_component_is_button(state, target))
        (void)snap_invoke(state->owner,
                          state->component_trigger_mouse_click_method,
                          target, NULL, &ok);
    return 1;
}

static int snap_fast_travel_window(
    dfu_ui_snap *state, dfu_osk_ui_pointer_contract *contract,
    void **window, void **panel, dfu_ui_snap_rect *usable)
{
    int active;
    void *klass;

    if (!state || !contract || !window || !panel || !usable ||
        !state->owner || !state->owner->api.object_get_class ||
        !snap_resolve(state) || !state->fast_travel_popup_class ||
        !snap_get_ui_pointer_contract(state, contract) ||
        !snap_active_window(state, contract, window, panel, usable,
                            &active) ||
        !*window || !active)
        return 0;
    klass = state->owner->api.object_get_class(*window);
    return klass == state->fast_travel_popup_class;
}

static void snap_fast_travel_forget_window(dfu_ui_snap *state)
{
    if (!state)
        return;
    state->fast_travel_window = NULL;
    state->fast_travel_begin_armed = 0;
    state->fast_travel_begin_release_fenced = 0;
    state->fast_travel_begin_a_owned = 0;
    state->fast_travel_dpad_fenced_mask = 0u;
    state->fast_travel_stick_fenced_mask = 0u;
}

static void snap_fast_travel_observe_window(dfu_ui_snap *state)
{
    dfu_osk_ui_pointer_contract contract;
    dfu_ui_snap_rect usable;
    void *window = NULL;
    void *panel = NULL;

    if (!state || !state->controller_mode || !state->owner ||
        dfu_osk_is_visible(state->owner) ||
        !snap_fast_travel_window(state, &contract, &window, &panel,
                                  &usable)) {
        if (state && state->fast_travel_window)
            snap_fast_travel_forget_window(state);
        return;
    }
    (void)panel;
    (void)usable;
    if (state->fast_travel_window == window) {
        /* The owner may remain open while the source A is released.  Clear
         * only the carried-entry fence; the shortcut itself stays one-shot. */
        if ((state->input_down_mask & (1u << 0)) == 0u)
            state->fast_travel_begin_release_fenced = 0;
        return;
    }
    if (state->active_window != window) {
        state->active_window = window;
        snap_exit_list_mode(state);
        snap_clear_selection(state);
        snap_stop_repeat(state);
    }
    state->fast_travel_window = window;
    state->fast_travel_begin_armed = 1;
    state->fast_travel_begin_a_owned = 0;
    state->fast_travel_begin_release_fenced =
        (state->input_down_mask & (1u << 0)) != 0u;
    /* A direction or left-stick level already present at the owner boundary
     * is carried input, not deliberate navigation in the new window. */
    state->fast_travel_dpad_fenced_mask =
        state->input_down_mask & DFU_UI_SNAP_FAST_TRAVEL_DPAD_MASK;
    state->fast_travel_stick_fenced_mask =
        state->fast_travel_stick_level_mask;
}

void dfu_ui_snap_note_fast_travel_axis(dfu_ui_snap *state, unsigned axis,
                                       float normalized)
{
    unsigned bit;

    if (!state || axis > 1u)
        return;
    if (!isfinite(normalized) ||
        fabsf(normalized) < DFU_UI_SNAP_FAST_TRAVEL_STICK_DEADZONE)
        normalized = 0.0f;
    bit = 1u << axis;
    if (normalized == 0.0f)
        state->fast_travel_stick_level_mask &= ~bit;
    else
        state->fast_travel_stick_level_mask |= bit;
    if (!state->controller_mode || !state->owner ||
        dfu_osk_is_visible(state->owner))
        return;
    snap_fast_travel_observe_window(state);
    if (!state->fast_travel_window)
        return;
    if ((state->fast_travel_stick_fenced_mask & bit) != 0u) {
        if (normalized == 0.0f)
            state->fast_travel_stick_fenced_mask &= ~bit;
        return;
    }
    if (normalized != 0.0f && state->fast_travel_begin_armed)
        state->fast_travel_begin_armed = 0;
}

int dfu_ui_snap_handle_fast_travel_button(dfu_ui_snap *state,
                                          unsigned direction, int down)
{
    unsigned bit;

    if (!state || direction > 3u || !state->controller_mode ||
        !state->owner || dfu_osk_is_visible(state->owner))
        return 0;
    snap_fast_travel_observe_window(state);
    if (!state->fast_travel_window)
        return 0;
    bit = DFU_UI_SNAP_DIRECTION_BIT(direction);
    if ((state->fast_travel_dpad_fenced_mask & bit) != 0u) {
        if (!down)
            state->fast_travel_dpad_fenced_mask &= ~bit;
        return 1;
    }
    if (down && state->fast_travel_begin_armed)
        state->fast_travel_begin_armed = 0;
    return 0;
}

int dfu_ui_snap_handle_fast_travel_a(dfu_ui_snap *state, int down)
{
    void *sender = NULL;
    snap_vector2 position = { 0.0f, 0.0f };
    void *parameters[2];
    int ok;

    if (!state || !state->controller_mode || !state->owner ||
        dfu_osk_is_visible(state->owner))
        return 0;
    snap_fast_travel_observe_window(state);
    if (!state->fast_travel_window)
        return 0;
    if (!down) {
        /* Real release path for the carried-entry fence.  The press that was
         * fenced at the owner boundary was never forwarded, so its release is
         * consumed here as well; otherwise one held-A sample would leave the
         * fence set for the whole visit and disable the default-Begin
         * convenience. */
        if (state->fast_travel_begin_release_fenced) {
            state->fast_travel_begin_release_fenced = 0;
            return 1;
        }
        if (!state->fast_travel_begin_a_owned)
            return 0;
        state->fast_travel_begin_a_owned = 0;
        return 1;
    }
    if (state->fast_travel_begin_release_fenced ||
        state->fast_travel_begin_a_owned)
        return 1;
    if (!state->fast_travel_begin_armed ||
        !state->fast_travel_begin_method)
        return 0;
    parameters[0] = &sender;
    parameters[1] = &position;
    state->fast_travel_begin_a_owned = 1;
    state->fast_travel_begin_armed = 0;
    (void)snap_invoke(state->owner, state->fast_travel_begin_method,
                      state->fast_travel_window, parameters, &ok);
    if (!ok) {
        /* Fail closed to the existing A path if the exact callback throws or
         * cannot be invoked; do not consume a failed synthetic activation. */
        state->fast_travel_begin_a_owned = 0;
        state->fast_travel_begin_armed = 1;
        return 0;
    }
    /* BeginButtonOnClickHandler may push the disease confirmation MessageBox.
     * Fence the source A at that newly exposed modal owner exactly as the
     * normal pointer activation path does. */
    snap_observe_modal_window(state);
    return 1;
}

int dfu_ui_snap_fast_travel_begin_armed(const dfu_ui_snap *state)
{
    return state && state->fast_travel_window &&
           state->fast_travel_begin_armed;
}

int dfu_ui_snap_handle_travel_map_axis(dfu_ui_snap *state, unsigned axis,
                                       float normalized)
{
    unsigned neutral_bit;

    if (!state || (axis != DFU_UI_SNAP_AXIS_RIGHT_X &&
                   axis != DFU_UI_SNAP_AXIS_RIGHT_Y))
        return 0;
    if (!state->controller_mode || !state->owner ||
        dfu_osk_is_visible(state->owner))
        return 0;
    /* Clear any stale Automap ownership as the exact TopWindow changes. */
    snap_automap_observe_window(state);
    snap_travel_map_observe_window(state);
    if (!state->travel_map_window || !state->travel_map_zoomed)
        return 0;
    normalized = snap_travel_map_axis_value(normalized);
    neutral_bit = axis == DFU_UI_SNAP_AXIS_RIGHT_X ? 1u : 2u;
    if (state->travel_map_right_fenced) {
        if (normalized == 0.0f)
            state->travel_map_right_neutral_mask |= neutral_bit;
        else
            state->travel_map_right_neutral_mask &= ~neutral_bit;
        state->travel_map_right_x = 0.0f;
        state->travel_map_right_y = 0.0f;
        if (state->travel_map_right_neutral_mask == 3u)
            state->travel_map_right_fenced = 0;
        return 1;
    }
    if (axis == DFU_UI_SNAP_AXIS_RIGHT_X)
        state->travel_map_right_x = normalized;
    else
        state->travel_map_right_y = normalized;
    return 1;
}

int dfu_ui_snap_travel_map_zoomed(const dfu_ui_snap *state)
{
    return state && state->travel_map_window && state->travel_map_zoomed;
}

/* Fallback cursor source for pointer activation when the owner pointer
 * contract is temporarily unavailable (managed UsingController flips
 * off on synthetic-mouse delta frames).  The live cursor is the last
 * position snap itself wrote and verified, in bottom-left surface
 * coordinates; surface dims come from the OSK surface contract, which
 * does not require UsingController. */
int dfu_ui_snap_get_live_cursor(const dfu_ui_snap *state, float *x, float *y,
                                int *surface_width, int *surface_height)
{
    dfu_osk_ui_pointer_contract contract;
    dfu_ui_snap_rect usable;
    void *window = NULL;
    void *panel = NULL;
    int active = 0;
    float point_x;
    float point_y;

    if (!state || !x || !y || !surface_width || !surface_height ||
        !state->live_cursor_valid || !state->owner ||
        !dfu_osk_get_ui_surface_contract(state->owner, surface_width,
                                         surface_height) ||
        *surface_width <= 0 || *surface_height <= 0 ||
        !isfinite(state->live_cursor_x) || !isfinite(state->live_cursor_y))
        return 0;
    /* The fallback must never fire in pure gameplay: there the failed
     * contract means the Activate key fallthrough (NPC talk, doors),
     * and the cached live cursor is stale menu geometry.  Require a
     * live DFU UI window and the point inside its usable rect. */
    memset(&contract, 0, sizeof(contract));
    contract.x = state->live_cursor_x;
    contract.y = state->live_cursor_y;
    contract.surface_width = *surface_width;
    contract.surface_height = *surface_height;
    if (!snap_active_window((dfu_ui_snap *)state, &contract, &window, &panel,
                            &usable, &active) ||
        !active || !window)
        return 0;
    /* dfHUD sits at the bottom of the window stack for the entire
     * gameplay session, so "an active window exists" is also true in
     * pure gameplay.  The HUD top window is exactly the gameplay case
     * where the Activate key fallthrough must be preserved.  Fail
     * closed: an unresolved HUD class (one-way resolve latch) must not
     * reopen the fallback in gameplay — use the owner WindowCount
     * (stack depth excluding HUD) as the backstop discriminator. */
    {
        void *window_class = state->owner->api.object_get_class
                                 ? state->owner->api.object_get_class(window)
                                 : NULL;

        if (window_class && state->hud_window_class &&
            window_class == state->hud_window_class)
            return 0;
        if (window_class && state->vid_player_window_class &&
            window_class == state->vid_player_window_class)
            return 0;
        if (!window_class || !state->hud_window_class) {
            int window_count = -1;

            if (!snap_character_read_window_count((dfu_ui_snap *)state,
                                                  &window_count) ||
                window_count <= 0)
                return 0;
        }
    }
    point_x = state->live_cursor_x;
    point_y = (float)*surface_height - state->live_cursor_y;
    if (point_x < usable.x || point_x >= usable.x + usable.width ||
        point_y < usable.y || point_y >= usable.y + usable.height)
        return 0;
    *x = state->live_cursor_x;
    *y = state->live_cursor_y;
    return 1;
}

int dfu_ui_snap_travel_map_pan_requested(const dfu_ui_snap *state)
{
    if (!dfu_ui_snap_travel_map_zoomed(state) ||
        state->travel_map_right_fenced)
        return 0;
    return state->travel_map_right_x != 0.0f ||
           state->travel_map_right_y != 0.0f;
}

float dfu_ui_snap_travel_map_cursor_axis(const dfu_ui_snap *state,
                                         unsigned axis)
{
    if (!dfu_ui_snap_travel_map_zoomed(state) ||
        state->travel_map_right_fenced)
        return 0.0f;
    if (axis == DFU_UI_SNAP_AXIS_RIGHT_X)
        return snap_travel_map_axis_value(state->travel_map_right_x);
    if (axis == DFU_UI_SNAP_AXIS_RIGHT_Y)
        return snap_travel_map_axis_value(state->travel_map_right_y);
    return 0.0f;
}

static int snap_owner_uses_controller_cursor(dfu_ui_snap *state)
{
    void *input_manager;
    int using_controller;
    int ok;

    if (!state || !state->owner ||
        !state->owner->input_manager_instance_method ||
        !state->owner->using_controller_method)
        return 0;
    input_manager = snap_invoke(state->owner,
                                state->owner->input_manager_instance_method,
                                NULL, NULL, &ok);
    if (!ok || !input_manager ||
        !snap_read_bool(state->owner, state->owner->using_controller_method,
                        input_manager, &using_controller))
        return 0;
    return using_controller;
}

static int snap_conversation_window(
    dfu_ui_snap *state, dfu_osk_ui_pointer_contract *contract,
    void **window, void **panel, dfu_ui_snap_rect *usable)
{
    int active;

    if (!state || !contract || !window || !panel || !usable ||
        !state->talk_window_class || !state->owner ||
        !state->owner->api.object_get_class ||
        !snap_get_ui_pointer_contract(state, contract) ||
        !snap_active_window(state, contract, window, panel, usable, &active) ||
        !active || !*window ||
        state->owner->api.object_get_class(*window) !=
            state->talk_window_class)
        return 0;
    return 1;
}

static int snap_conversation_is_active(dfu_ui_snap *state)
{
    return state && state->conversation_window && state->talk_window_class &&
           state->owner && state->owner->api.object_get_class &&
           state->owner->api.object_get_class(state->conversation_window) ==
               state->talk_window_class;
}

static int snap_conversation_left_index_from_owner(dfu_ui_snap *state,
                                                    void *window,
                                                    int *index)
{
    int32_t option;
    int32_t category;

    if (!state || !window || !index || !state->talk_selected_option_field ||
        !state->talk_selected_category_field ||
        !snap_read_i32_field(state->owner, window,
                             state->talk_selected_option_field, &option) ||
        !snap_read_i32_field(state->owner, window,
                             state->talk_selected_category_field,
                             &category))
        return 0;
    if (option == DFU_UI_SNAP_TALK_OPTION_TELL_ME_ABOUT) {
        *index = 0;
        return 1;
    }
    if (option != DFU_UI_SNAP_TALK_OPTION_WHERE_IS) {
        *index = 0;
        return 0;
    }
    switch (category) {
    case DFU_UI_SNAP_TALK_CATEGORY_LOCATION:
        *index = 1;
        return 1;
    case DFU_UI_SNAP_TALK_CATEGORY_PEOPLE:
        *index = 2;
        return 1;
    case DFU_UI_SNAP_TALK_CATEGORY_THINGS:
        *index = 3;
        return 1;
    case DFU_UI_SNAP_TALK_CATEGORY_WORK:
        *index = 4;
        return 1;
    default:
        *index = 1;
        return 1;
    }
}

static void snap_conversation_observe_window(dfu_ui_snap *state)
{
    dfu_osk_ui_pointer_contract contract;
    dfu_ui_snap_rect usable;
    void *window = NULL;
    void *panel = NULL;
    int active = 0;

    if (!state || !state->controller_mode || !state->owner ||
        dfu_osk_is_visible(state->owner) ||
        !state->owner->api.object_get_class || !snap_resolve(state) ||
        !state->talk_window_class)
        return;
    if (!snap_get_ui_pointer_contract(state, &contract) ||
        !snap_active_window(state, &contract, &window, &panel, &usable,
                            &active) ||
        !active || !window ||
        state->owner->api.object_get_class(window) !=
            state->talk_window_class) {
        state->conversation_window = NULL;
        state->conversation_left_index_valid = 0;
        state->conversation_controller_selection_valid = 0;
        state->conversation_pointer_owned = 0;
        return;
    }
    if (state->conversation_window != window) {
        if (state->active_window != window) {
            state->active_window = window;
            snap_exit_list_mode(state);
            snap_clear_selection(state);
            state->repeat_active = 0;
            state->repeat_next_ns = 0;
        }
        state->conversation_window = window;
        state->conversation_left_index_valid = 0;
        state->conversation_controller_selection_valid = 0;
        state->conversation_pointer_owned = 0;
        /* A shoulder that was already held before the talk window became the
         * TopWindow must not generate a shortcut edge on entry. */
        state->conversation_owned_mask |= state->conversation_level_mask;
    }
}

static int snap_trigger_conversation_button(dfu_ui_snap *state, void *button)
{
    int ok;

    if (!state || !button || !state->owner ||
        !state->component_trigger_mouse_click_method)
        return 0;
    (void)snap_invoke(state->owner,
                      state->component_trigger_mouse_click_method, button,
                      NULL, &ok);
    return ok;
}

static int snap_dispatch_conversation_left(dfu_ui_snap *state, void *window,
                                            void *panel, int next)
{
    int current_index;
    int target_index;
    int32_t option;
    void *button;

    if (!state || !window || !panel ||
        !state->talk_selected_option_field ||
        !snap_read_i32_field(state->owner, window,
                             state->talk_selected_option_field, &option))
        return 0;
    /* The managed window is authoritative.  The cached index is only an
     * edge-lifetime/diagnostic value and must not preserve a stale category
     * after the owner rebuilds its controls. */
    if (!snap_conversation_left_index_from_owner(state, window,
                                                 &current_index))
        return 0;
    if (current_index < 0 ||
        current_index >= DFU_UI_SNAP_CONVERSATION_LEFT_COUNT)
        return 0;
    target_index = next
        ? (current_index + 1) % DFU_UI_SNAP_CONVERSATION_LEFT_COUNT
        : (current_index + DFU_UI_SNAP_CONVERSATION_LEFT_COUNT - 1) %
              DFU_UI_SNAP_CONVERSATION_LEFT_COUNT;
    button = snap_find_conversation_button(
        state, panel, snap_conversation_left_names[target_index]);
    if (!button)
        return 0;

    /* The four category handlers are guarded by selectedTalkOption ==
     * WhereIs.  A single shoulder step into a category therefore first uses
     * the owner's WhereIs button, then invokes the requested category's own
     * handler.  This preserves the owner state machine and its events. */
    if (target_index >= 1 && option != DFU_UI_SNAP_TALK_OPTION_WHERE_IS) {
        void *where_button = snap_find_conversation_button(
            state, panel, DFU_UI_SNAP_TALK_WHERE_BUTTON_NAME);

        if (!where_button || !snap_trigger_conversation_button(state,
                                                                 where_button))
            return 0;
    }
    if (!snap_trigger_conversation_button(state, button))
        return 0;
    state->conversation_left_index = target_index;
    state->conversation_left_index_valid = 1;
    /* The owner rebuilt the topic list through the authentic button callback;
     * any generic D-pad row identity from the previous topic set is stale.
     * Rebase native selection/cursor state on the owner's first valid topic. */
    {
        dfu_osk_ui_pointer_contract contract;
        dfu_ui_snap_rect usable;
        snap_walk walk;

        memset(&walk, 0, sizeof(walk));
        if (!snap_conversation_window(state, &contract, &window, &panel,
                                      &usable) ||
            !snap_synchronize_conversation_topic_selection(
                state, window, panel, &contract, &usable, &walk)) {
            snap_exit_list_mode(state);
            snap_clear_selection(state);
        }
    }
    return 1;
}

static void *snap_talk_tone_button(dfu_ui_snap *state, void *window,
                                   int tone)
{
    void *button = NULL;
    int enabled;

    if (!state || !window || tone < 0 ||
        tone >= DFU_UI_SNAP_CONVERSATION_TONE_COUNT ||
        !state->talk_tone_button_fields[tone] || !state->owner ||
        !state->owner->api.field_get_value)
        return NULL;
    state->owner->api.field_get_value(
        window, state->talk_tone_button_fields[tone], &button);
    if (!button || !snap_component_is_button(state, button) ||
        !snap_read_bool(state->owner, state->component_enabled_method, button,
                        &enabled) || !enabled)
        return NULL;
    return button;
}

static int snap_dispatch_conversation_tone(dfu_ui_snap *state, void *window,
                                            int next)
{
    int32_t current_tone;
    int32_t selected_tone;
    int target_tone;
    void *button;

    if (!state || !window || !state->talk_selected_tone_field ||
        !snap_read_i32_field(state->owner, window,
                             state->talk_selected_tone_field,
                             &current_tone) ||
        current_tone < 0 || current_tone >= DFU_UI_SNAP_CONVERSATION_TONE_COUNT)
        return 0;
    target_tone = next
        ? (current_tone + 1) % DFU_UI_SNAP_CONVERSATION_TONE_COUNT
        : (current_tone + DFU_UI_SNAP_CONVERSATION_TONE_COUNT - 1) %
              DFU_UI_SNAP_CONVERSATION_TONE_COUNT;
    button = snap_talk_tone_button(state, window, target_tone);
    if (!button || !snap_trigger_conversation_button(state, button) ||
        !snap_read_i32_field(state->owner, window,
                             state->talk_selected_tone_field,
                             &selected_tone) ||
        selected_tone != target_tone)
        return 0;
    return 1;
}

int dfu_ui_snap_handle_conversation_button(dfu_ui_snap *state,
                                           unsigned button, int down)
{
    unsigned bit;
    int active;

    if (!state ||
        (button != DFU_UI_SNAP_BUTTON_L1 &&
         button != DFU_UI_SNAP_BUTTON_R1 &&
         button != DFU_UI_SNAP_BUTTON_L2 &&
         button != DFU_UI_SNAP_BUTTON_R2))
        return 0;
    bit = 1u << button;
    snap_conversation_observe_window(state);
    if ((state->conversation_owned_mask & bit) != 0u) {
        if (!down) {
            state->conversation_owned_mask &= ~bit;
            state->conversation_level_mask &= ~bit;
        }
        return 1;
    }
    if (!down) {
        state->conversation_level_mask &= ~bit;
        return 0;
    }
    if ((state->conversation_level_mask & bit) != 0u)
        return snap_conversation_is_active(state);
    state->conversation_level_mask |= bit;
    active = snap_conversation_is_active(state);
    if (!active)
        return 0;

    /* Claim the complete physical edge, including its release, before
     * dispatch.  A missing managed target is consumed fail-closed so the
     * global gameplay mapping cannot leak through an active conversation. */
    state->conversation_owned_mask |= bit;
    {
        dfu_osk_ui_pointer_contract contract;
        dfu_ui_snap_rect usable;
        void *window = NULL;
        void *panel = NULL;
        int dispatched = 0;

        if (snap_conversation_window(state, &contract, &window, &panel,
                                     &usable)) {
            if (button == DFU_UI_SNAP_BUTTON_L1)
                dispatched = snap_dispatch_conversation_left(
                    state, window, panel, 0);
            else if (button == DFU_UI_SNAP_BUTTON_L2)
                dispatched = snap_dispatch_conversation_left(
                    state, window, panel, 1);
            else if (button == DFU_UI_SNAP_BUTTON_R1)
                dispatched = snap_dispatch_conversation_tone(
                    state, window, 1);
            else
                dispatched = snap_dispatch_conversation_tone(
                    state, window, 0);
        }
        (void)dispatched;
    }
    return 1;
}

static void snap_clear_selection(dfu_ui_snap *state)
{
    if (!state)
        return;
    state->selected_identity = 0;
    state->selected_listbox = NULL;
    state->selected_list_index = -1;
    state->selected_is_list_row = 0;
    state->conversation_controller_selection_valid = 0;
    snap_inventory_forget_selection(state);
}

static void snap_exit_list_mode(dfu_ui_snap *state)
{
    void *input_manager = NULL;
    int visible = 1;
    int read_ok = 0;
    int write_ok = 0;
    int ok;

    if (!state || !state->list_mode)
        return;
    if (state->list_cursor_visible_saved_valid)
        visible = state->list_cursor_visible_saved;
    if (state->owner && state->cursor_visible_offset_valid)
        input_manager = snap_invoke(
            state->owner, state->owner->input_manager_instance_method, NULL,
            NULL, &ok);
    if (input_manager) {
        int current_visible = 0;

        read_ok = snap_read_cursor_visible(state, input_manager,
                                           &current_visible);
        write_ok = snap_write_cursor_visible(state, input_manager, visible);
    }
    snap_diag_list_mode(state, "list-exit", visible, read_ok, write_ok);
    state->list_mode = 0;
    state->list_cursor_visible_saved = 0;
    state->list_cursor_visible_saved_valid = 0;
    state->list_a_owned = 0;
    state->repeat_active = 0;
    state->repeat_next_ns = 0;
}

static void snap_console_cursor_clear(dfu_ui_snap *state)
{
    if (!state)
        return;
    state->console_cursor_input_manager = NULL;
    state->console_cursor_visible_saved = 0;
    state->console_cursor_visible_saved_valid = 0;
    state->console_cursor_hidden = 0;
}

static void snap_restore_console_cursor(dfu_ui_snap *state)
{
    if (!state || !state->console_cursor_hidden ||
        !state->console_cursor_visible_saved_valid ||
        !state->console_cursor_input_manager)
        return;
    if (snap_write_cursor_visible(
            state, state->console_cursor_input_manager,
            state->console_cursor_visible_saved))
        snap_console_cursor_clear(state);
}

static void snap_sync_console_cursor(dfu_ui_snap *state, void *input_manager)
{
    int console_open;
    int visible;

    if (!state || !state->owner || !input_manager ||
        !snap_resolve(state) || !state->cursor_visible_offset_valid)
        return;

    /* This is the authentic ConsoleUI.IsOpen boundary.  Do not use OSK
     * visibility here: ConsoleUI intentionally remains open while the OSK is
     * shown, and the console may also be operated without the OSK. */
    console_open = dfu_osk_get_console_open_state(state->owner);
    if (console_open == 1) {
        if (state->console_cursor_hidden &&
            state->console_cursor_input_manager != input_manager) {
            /* InputManager is a singleton in the owner build.  If a runtime
             * replacement ever appears, do not carry the old save into the
             * new object; capture the new object's exact prior state. */
            snap_console_cursor_clear(state);
        }
        if (!state->console_cursor_hidden) {
            if (!snap_read_cursor_visible(state, input_manager, &visible))
                return;
            state->console_cursor_input_manager = input_manager;
            state->console_cursor_visible_saved = visible;
            state->console_cursor_visible_saved_valid = 1;
            state->console_cursor_hidden = 1;
        }
        /* The owner can rewrite cursorVisible before each OnGUI call.  Enforce
         * the console-only draw gate at the exact boundary that consumes it,
         * leaving pointer coordinates and normal pointer mode untouched. */
        (void)snap_write_cursor_visible(state, input_manager, 0);
        return;
    }

    if (console_open == 0) {
        if (!state->console_cursor_hidden)
            return;
        if (state->console_cursor_input_manager != input_manager)
            return;
        if (!state->console_cursor_visible_saved_valid)
            return;
        if (snap_write_cursor_visible(
                state, input_manager,
                state->console_cursor_visible_saved))
            snap_console_cursor_clear(state);
        return;
    }

    /* Fail closed if the optional ConsoleUI contract is temporarily
     * unavailable after we have already hidden the cursor. */
    if (state->console_cursor_hidden &&
        state->console_cursor_input_manager == input_manager)
        (void)snap_write_cursor_visible(state, input_manager, 0);
}

static void snap_observe_modal_window(dfu_ui_snap *state)
{
    dfu_osk_ui_pointer_contract contract;
    dfu_ui_snap_rect usable;
    void *window = NULL;
    void *panel = NULL;
    int active = 0;
    int pointer_available;
    int surface_width;
    int surface_height;
    int source_a_fenced;

    if (!state || !state->controller_mode || !state->owner ||
        dfu_osk_is_visible(state->owner) ||
        !state->owner->api.object_get_class || !snap_resolve(state) ||
        !state->message_box_class)
        return;

    pointer_available = dfu_osk_get_ui_pointer_contract(state->owner,
                                                        &contract);
    if (!pointer_available) {
        if (!dfu_osk_get_ui_surface_contract(state->owner, &surface_width,
                                             &surface_height))
            return;
        contract.x = (float)surface_width * 0.5f;
        contract.y = (float)surface_height * 0.5f;
        contract.surface_width = surface_width;
        contract.surface_height = surface_height;
    }
    if (!snap_active_window(state, &contract, &window, &panel, &usable,
                            &active) || !active || !window)
        return;

    /* CharacterSheet remains on the UI stack while MessageBox, Inventory,
     * and other child windows become TopWindow.  Observe that exact stack
     * transition before the modal-specific state below clears generic
     * selection. */
    snap_character_observe_active_window(state, window);

    if (state->owner->api.object_get_class(window) !=
        state->message_box_class) {
        /* Keep the already-qualified edge fences until their physical
         * releases arrive.  If A is still down when the child returns, use
         * the existing modal_blocked_mask as the parent release fence. */
        if (state->modal_window) {
            source_a_fenced =
                ((state->modal_blocked_mask |
                  state->confirmation_owned_mask) &
                 DFU_UI_SNAP_CONFIRMATION_A_MASK) != 0u;
            if ((state->input_down_mask &
                 (1u << DFU_UI_SNAP_BUTTON_A)) != 0u &&
                (state->confirmation_owned_mask &
                 DFU_UI_SNAP_CONFIRMATION_A_MASK) == 0u) {
                state->modal_blocked_mask |=
                    1u << DFU_UI_SNAP_BUTTON_A;
                source_a_fenced = 1;
            }
            if (state->active_window == state->modal_window)
                state->active_window = NULL;
            snap_exit_list_mode(state);
            snap_clear_selection(state);
            if (source_a_fenced) {
                snap_diag_marker(state, "MODAL_CLOSE_SOURCE_A", NULL);
                snap_diag_marker(state, "PARENT_A_FENCE_SET", NULL);
            }
        }
        state->modal_window = NULL;
        state->pointer_stale_for_new_modal = 0;
        state->modal_entry_pointer_valid = 0;
        return;
    }

    if (state->modal_window == window) {
        /* BaseScreenComponent.Update can recompute hover from the inherited
         * controller coordinates on every frame.  Keep only the pointer
         * fields clear until a real movement hands pointer ownership back. */
        if (state->pointer_stale_for_new_modal)
            snap_clear_modal_pointer_state(state, panel, &usable);
        return;
    }

    /* This is the owner lifecycle boundary: the new MessageBox is now the
     * active TopWindow.  Fence every logical level that was already down,
     * including a held D-pad direction and any source A/B press. */
    snap_exit_list_mode(state);
    snap_clear_selection(state);
    state->inventory_a_owned = 0;
    state->class_window = NULL;
    state->class_pointer_owned = 0;
    state->class_a_armed = 0;
    state->active_window = window;
    state->modal_window = window;
    state->modal_blocked_mask |= state->input_down_mask;
    state->pointer_stale_for_new_modal = 1;
    state->modal_entry_pointer_x = contract.x;
    state->modal_entry_pointer_y = contract.y;
    state->modal_entry_pointer_valid = pointer_available != 0;
    snap_clear_modal_pointer_state(state, panel, &usable);
    snap_diag_marker(state, "MODAL_POINTER_STALE_SET", NULL);
    state->owned_dpad_mask = 0;
    snap_stop_repeat(state);
}

void dfu_ui_snap_note_button_state(dfu_ui_snap *state, unsigned button,
                                   int down)
{
    unsigned bit;
    int was_character_child;

    if (!state || button >= sizeof(state->input_down_mask) * CHAR_BIT)
        return;
    bit = 1u << button;
#if DFU_UI_SNAP_PHASE45_STANDARD_LIST_RUNTIME == 1
    if (down && snap_standard_list_probe_button(button))
        state->standard_list_probe_armed = 1;
#endif
    was_character_child = state->character_sheet_child_active;
    /* A fresh physical A press never inherits fences left over from a
     * previous press (an up consumed by a sibling handler used to leave
     * one latch armed and eat the next press: close/reopen needed two
     * taps).  Fences are per-press; poll-level repeats of the same held
     * press keep theirs because the level bit is already set.  The clear
     * is applied AFTER the observers below: the modal observer can
     * re-arm the parent fence on this very note when the held level bit
     * was just set, which would otherwise eat the fresh press. */
    {
        int fresh_physical_a =
            down && button == (unsigned)DFU_UI_SNAP_BUTTON_A &&
            (state->input_down_mask & bit) == 0u;

        if (down)
            state->input_down_mask |= bit;
        else
            state->input_down_mask &= ~bit;
        snap_observe_modal_window(state);
        if (state->controller_mode && state->owner &&
            !dfu_osk_is_visible(state->owner))
            snap_character_observe_window(state);
        if (fresh_physical_a) {
            state->modal_blocked_mask &= ~bit;
            state->confirmation_owned_mask &=
                ~DFU_UI_SNAP_CONFIRMATION_A_MASK;
            state->character_sheet_return_blocked_mask &= ~bit;
        }
    }
    if (!down && was_character_child &&
        state->character_sheet_return_pending)
        state->character_sheet_return_blocked_mask |= bit;
    if (state->controller_mode && state->owner &&
        !dfu_osk_is_visible(state->owner))
        snap_fast_travel_observe_window(state);
    if (state->controller_mode && state->owner &&
        !dfu_osk_is_visible(state->owner))
        snap_trade_observe_window(state);
    if (state->controller_mode && state->owner &&
        !dfu_osk_is_visible(state->owner))
#if DFU_UI_SNAP_PHASE45_STANDARD_LIST_RUNTIME == 1
        snap_standard_list_observe_window(state);
#else
        snap_phase44_food_list_observe_window(state);
#endif
    if (state->controller_mode && state->owner &&
        !dfu_osk_is_visible(state->owner))
        snap_npc_choice_observe_window(state);
    /* Controller polling reports A on every frame.  Resolve exact class
     * entry on that real level before dfu_ui_snap_handle_a() decides whether
     * this is a carried press or the release that re-arms the class owner. */
    if (button == 0u && state->controller_mode && state->owner &&
        !dfu_osk_is_visible(state->owner))
        snap_class_observe_window(state);
}

int dfu_ui_snap_consume_modal_button(dfu_ui_snap *state, unsigned button,
                                     int down)
{
    unsigned bit;
    int consumed = 0;

    if (!state || button >= sizeof(state->modal_blocked_mask) * CHAR_BIT)
        return 0;
    bit = 1u << button;
    if ((state->modal_blocked_mask & bit) != 0u) {
        consumed = 1;
        if (!down) {
            state->modal_blocked_mask &= ~bit;
            if (button == DFU_UI_SNAP_BUTTON_A && !state->modal_window)
                snap_diag_marker(state, "PARENT_A_FENCE_RELEASED", NULL);
        }
    }
    if ((state->character_sheet_return_blocked_mask & bit) != 0u) {
        consumed = 1;
        if (!down)
            state->character_sheet_return_blocked_mask &= ~bit;
    }
    /* This up ends the physical press: retire the sibling confirmation
     * latch too, or it survives shadowed and eats the next fresh press. */
    if (!down)
        state->confirmation_owned_mask &= ~bit;
    if (!consumed)
        return 0;
    if (!down && button == 0u)
        state->inventory_a_owned = 0;
    return consumed;
}

static int snap_select_list_target(dfu_ui_snap *state,
                                   const snap_target_metadata *metadata)
{
    int32_t selected_index;
    int ok;

    if (!metadata)
        return 0;
    if (!metadata->is_list_row)
        return 1;
    if (!state || !metadata->listbox ||
        !state->listbox_selected_index_method ||
        !state->listbox_select_index_method)
        return 0;
    if (!snap_read_i32(state->owner, state->listbox_selected_index_method,
                       metadata->listbox, &selected_index))
        return 0;
    if (selected_index != metadata->list_index) {
        int32_t target_index = metadata->list_index;
        void *parameters[1];

        parameters[0] = &target_index;
        (void)snap_invoke(state->owner, state->listbox_select_index_method,
                          metadata->listbox, parameters, &ok);
        if (!ok ||
            !snap_read_i32(state->owner, state->listbox_selected_index_method,
                           metadata->listbox, &selected_index) ||
            selected_index != metadata->list_index)
            return 0;
    }
    return 1;
}

static void snap_enter_list_mode(dfu_ui_snap *state)
{
    void *input_manager = NULL;
    int saved_visible = 1;
    int read_ok = 0;
    int write_ok = 0;
    int adopted_pointer_transition = 0;
    int ok;

    if (!state || state->list_mode)
        return;
    if (state->owner && state->owner->input_manager_instance_method)
        input_manager = snap_invoke(
            state->owner, state->owner->input_manager_instance_method, NULL,
            NULL, &ok);
    /* The global TopWindow transition may already have hidden this exact
     * ListBox cursor before the owner-specific observer admits its logical
     * SelectedIndex row.  Transfer the original visibility save into list
     * mode instead of saving the already-hidden value a second time. */
    if (input_manager && state->pointer_transition_dormant &&
        state->pointer_transition_input_manager == input_manager &&
        state->pointer_transition_window == state->active_window &&
        state->pointer_transition_listbox == state->selected_listbox) {
        saved_visible = state->pointer_transition_visible_saved;
        read_ok = state->pointer_transition_visible_saved_valid;
        adopted_pointer_transition = 1;
    } else if (input_manager &&
        snap_read_cursor_visible(state, input_manager, &saved_visible)) {
        read_ok = 1;
        state->list_cursor_visible_saved = saved_visible;
        state->list_cursor_visible_saved_valid = 1;
    } else {
        state->list_cursor_visible_saved = 1;
        state->list_cursor_visible_saved_valid = 0;
    }
    if (adopted_pointer_transition) {
        state->list_cursor_visible_saved = saved_visible;
        state->list_cursor_visible_saved_valid = read_ok;
        state->pointer_transition_dormant = 0;
    }
    if (input_manager)
        write_ok = snap_write_cursor_visible(state, input_manager, 0);
    state->list_mode = 1;
    state->list_a_owned = 0;
    /* A list owns navigation from this moment: the selected row is the
     * indicator until real stick movement takes the pointer back. */
    state->cursor_pointer_latched = 0;
    snap_diag_list_mode(state, "list-enter", saved_visible, read_ok, write_ok);
}

static const snap_target_metadata *snap_metadata_for_identity(
    const snap_walk *walk, uintptr_t identity)
{
    if (!walk || identity == 0)
        return NULL;
    for (size_t index = 0; index < walk->target_count; ++index) {
        if (walk->targets[index].identity == identity)
            return &walk->metadata[index];
    }
    return NULL;
}

static int snap_keep_list_selection_visible(dfu_ui_snap *state,
                                            void *listbox,
                                            int32_t selected_index)
{
    dfu_osk *owner;
    dfu_ui_snap_rect list_rect;
    snap_vector2 list_size;
    void *items;
    void *items_class;
    void *items_count_method;
    void *items_item_method;
    int32_t count;
    int32_t scroll_index;
    int32_t row_spacing;
    double selected_top = 0.0;
    double selected_bottom = 0.0;
    double content_height = 0.0;
    int selected_found = 0;
    int ok;

    if (!state || !state->owner || !listbox || selected_index < 0 ||
        !state->listbox_list_items_method ||
        !state->listbox_scroll_index_method ||
        !state->listbox_row_spacing_method ||
        !state->component_rectangle_method ||
        !state->component_size_method ||
        !state->owner->api.object_get_class ||
        !state->owner->api.class_get_method_from_name)
        return 0;
    owner = state->owner;
    if (!snap_read_rect(owner, state->component_rectangle_method, listbox,
                        &list_rect) || !isfinite(list_rect.height) ||
        list_rect.height <= 0.0f ||
        !snap_read_vector2(owner, state->component_size_method, listbox,
                           &list_size) ||
        !isfinite(list_size.y) || list_size.y <= 0.0f ||
        !snap_read_i32(owner, state->listbox_scroll_index_method, listbox,
                       &scroll_index) ||
        !snap_read_i32(owner, state->listbox_row_spacing_method, listbox,
                       &row_spacing) ||
        row_spacing < 0)
        return 0;
    items = snap_invoke(owner, state->listbox_list_items_method, listbox,
                        NULL, &ok);
    if (!ok || !items)
        return 0;
    items_class = owner->api.object_get_class(items);
    if (!items_class)
        return 0;
    items_count_method = owner->api.class_get_method_from_name(
        items_class, "get_Count", 0);
    items_item_method = owner->api.class_get_method_from_name(
        items_class, "get_Item", 1);
    if (!items_count_method || !items_item_method ||
        !snap_read_i32(owner, items_count_method, items, &count) || count < 0 ||
        (uint32_t)count > DFU_UI_SNAP_MAX_COMPONENTS ||
        selected_index >= count)
        return 0;

    for (int32_t index = 0; index < count; ++index) {
        void *parameters[1];
        void *item;
        void *text_label_field;
        void *label;
        void *text_height_method;
        int32_t text_height;

        if (index == selected_index) {
            selected_top = content_height;
            selected_found = 1;
        }
        parameters[0] = &index;
        item = snap_invoke(owner, items_item_method, items, parameters, &ok);
        if (!ok || !item)
            return 0;
        text_label_field = snap_object_field(owner, item, "textLabel");
        if (!text_label_field || !owner->api.field_get_value)
            return 0;
        label = NULL;
        owner->api.field_get_value(item, text_label_field, &label);
        if (!label)
            return 0;
        text_height_method = snap_object_method(owner, label,
                                                "get_TextHeight", 0);
        if (!text_height_method ||
            !snap_read_i32(owner, text_height_method, label, &text_height) ||
            text_height <= 0)
            return 0;
        content_height += (double)text_height;
        if (index == selected_index)
            selected_bottom = content_height;
        if (index + 1 < count)
            content_height += (double)row_spacing;
    }
    if (!selected_found || !isfinite(content_height) ||
        !isfinite(selected_top) || !isfinite(selected_bottom))
        return 0;

    /* ListBox.ScrollIndex is pixels for the owner's PixelWise topic list.
     * Keep the actual drawn text bounds inside the live ListBox viewport. */
    if (selected_top >= (double)scroll_index &&
        selected_bottom <= (double)scroll_index +
                               (double)list_size.y)
        return 1;

    {
        double desired = selected_top < (double)scroll_index
                             ? selected_top
                             : selected_bottom - (double)list_size.y;
        double max_scroll = content_height - (double)list_size.y;
        int32_t desired_index;

        if (!isfinite(desired) || !isfinite(max_scroll))
            return 0;
        if (max_scroll < 0.0)
            max_scroll = 0.0;
        desired = ceil(desired);
        if (desired < 0.0)
            desired = 0.0;
        if (desired > ceil(max_scroll))
            desired = ceil(max_scroll);
        if (desired > (double)INT32_MAX)
            return 0;
        desired_index = (int32_t)desired;
        if (desired_index == scroll_index)
            return 1;

        if (desired_index > scroll_index && state->listbox_scroll_down_method) {
            for (unsigned step = 0;
                 step < DFU_UI_SNAP_CONVERSATION_MAX_SCROLL_STEPS;
                 ++step) {
                int32_t current;

                (void)snap_invoke(owner, state->listbox_scroll_down_method,
                                  listbox, NULL, &ok);
                if (!ok || !snap_read_i32(owner,
                                          state->listbox_scroll_index_method,
                                          listbox, &current))
                    return 0;
                if (current >= desired_index)
                    return current == desired_index;
            }
            return 0;
        }
        if (desired_index < scroll_index && state->listbox_scroll_up_method) {
            for (unsigned step = 0;
                 step < DFU_UI_SNAP_CONVERSATION_MAX_SCROLL_STEPS;
                 ++step) {
                int32_t current;

                (void)snap_invoke(owner, state->listbox_scroll_up_method,
                                  listbox, NULL, &ok);
                if (!ok || !snap_read_i32(owner,
                                          state->listbox_scroll_index_method,
                                          listbox, &current))
                    return 0;
                if (current <= desired_index)
                    return current == desired_index;
            }
            return 0;
        }
        return 0;
    }
}

static int snap_listbox_item_count(dfu_ui_snap *state, void *listbox,
                                   int32_t *count_out);

static int snap_advance_list_row(dfu_ui_snap *state, const snap_walk *walk,
                                 dfu_ui_snap_direction direction, int wrap,
                                 void **listbox_out, int32_t *index_out)
{
    const snap_target_metadata *metadata;
    void *method;
    int32_t current_index;
    int32_t selected_index;
    void *parameters[1];
    int ok;

    if (!state || !state->owner || !walk ||
        (direction != DFU_UI_SNAP_UP && direction != DFU_UI_SNAP_DOWN) ||
        !listbox_out || !index_out || state->selected_identity == 0)
        return SNAP_LIST_NOT_APPLICABLE;
    metadata = snap_metadata_for_identity(walk, state->selected_identity);
    if (!metadata || !metadata->is_list_row || !metadata->listbox)
        return SNAP_LIST_NOT_APPLICABLE;
    if (!state->listbox_selected_index_method ||
        !state->listbox_select_index_method ||
        !state->listbox_select_previous_method ||
        !state->listbox_select_next_method)
        return SNAP_LIST_BLOCKED;

    if (!snap_read_i32(state->owner, state->listbox_selected_index_method,
                       metadata->listbox, &current_index))
        return SNAP_LIST_BLOCKED;
    selected_index = metadata->list_index;
    if (current_index != selected_index) {
        parameters[0] = &selected_index;
        (void)snap_invoke(state->owner, state->listbox_select_index_method,
                          metadata->listbox, parameters, &ok);
        if (!ok ||
            !snap_read_i32(state->owner, state->listbox_selected_index_method,
                           metadata->listbox, &current_index) ||
            current_index != selected_index)
            return SNAP_LIST_BLOCKED;
    }

    method = direction == DFU_UI_SNAP_UP
        ? state->listbox_select_previous_method
        : state->listbox_select_next_method;
    (void)snap_invoke(state->owner, method, metadata->listbox, NULL, &ok);
    if (!ok ||
        !snap_read_i32(state->owner, state->listbox_selected_index_method,
                       metadata->listbox, &current_index))
        return SNAP_LIST_BLOCKED;
    if (current_index == selected_index) {
        /* Owner lists normally clamp at the first/last row.  The save/load
         * list is the one surface where the operator asked for wrap-around:
         * Up on the first save goes to the last, Down on the last goes to the
         * first.  Only the exact save window reaches this branch. */
        int32_t count;
        int32_t target;
        if (!wrap || !snap_listbox_item_count(state, metadata->listbox,
                                              &count) ||
            count <= 1)
            return SNAP_LIST_BOUNDARY;
        target = direction == DFU_UI_SNAP_UP ? count - 1 : 0;
        if (target == selected_index)
            return SNAP_LIST_BOUNDARY;
        parameters[0] = &target;
        (void)snap_invoke(state->owner, state->listbox_select_index_method,
                          metadata->listbox, parameters, &ok);
        if (!ok ||
            !snap_read_i32(state->owner, state->listbox_selected_index_method,
                           metadata->listbox, &current_index) ||
            current_index != target)
            return SNAP_LIST_BLOCKED;
    }
    if (current_index < 0)
        return SNAP_LIST_BLOCKED;
    if (snap_conversation_is_active(state) &&
        !snap_keep_list_selection_visible(state, metadata->listbox,
                                          current_index))
        return SNAP_LIST_BLOCKED;
    if (state->standard_list_window &&
        metadata->listbox == state->standard_listbox &&
        !snap_reveal_list_selection(state, metadata->listbox, current_index))
        return SNAP_LIST_BLOCKED;
    /* The generic single-ListBox surface scrolls its adopted list on every
     * row change so the reveal happens before the caller re-collects the
     * walk.  snap_reveal_list_selection() already dispatches PixelWise to
     * snap_keep_list_selection_visible().  A temporarily unreflectable
     * viewport must not swallow an owner move that SelectNext/SelectPrevious
     * already applied, so this step is best effort rather than blocking. */
    if (state->single_list_window &&
        metadata->listbox == state->single_list_listbox)
        (void)snap_reveal_list_selection(state, metadata->listbox,
                                         current_index);
    *listbox_out = metadata->listbox;
    *index_out = current_index;
    return SNAP_LIST_MOVED;
}

static int snap_write_cursor(dfu_ui_snap *state,
                             const dfu_osk_ui_pointer_contract *contract,
                             const dfu_ui_snap_rect *rect,
                             int initialize_controller)
{
    dfu_osk *owner;
    void *input_manager;
    snap_vector2 position;
    snap_vector2 verify_position;
    snap_rect_value cursor_rect;
    snap_rect_value verify_rect;
    int32_t width;
    int32_t height;
    int ok;
    int using_controller;
    unsigned char using_controller_value = 1u;
    float cursor_x;
    float cursor_y;

    if (!state || !state->owner || !contract || !rect ||
        !state->cursor_offsets_valid || !state->owner->api.field_get_value ||
        !state->owner->api.object_unbox)
        return 0;
    if (!dfu_ui_snap_cursor_for_rect(rect, contract->surface_width,
                                     contract->surface_height, &cursor_x,
                                     &cursor_y))
        return 0;
    owner = state->owner;
    input_manager = snap_invoke(owner, owner->input_manager_instance_method,
                                NULL, NULL, &ok);
    if (!ok || !input_manager)
        return 0;
    if (!snap_read_i32_field(owner, input_manager, state->cursor_width_field,
                             &width) ||
        !snap_read_i32_field(owner, input_manager, state->cursor_height_field,
                             &height) ||
        width <= 0 || height <= 0 || width > 4096 || height > 4096)
        return 0;
    position.x = cursor_x;
    position.y = cursor_y;
    cursor_rect.x = cursor_x;
    cursor_rect.y = (float)contract->surface_height - cursor_y;
    cursor_rect.width = (float)width;
    cursor_rect.height = (float)height;
    memcpy((unsigned char *)input_manager + state->cursor_position_offset,
           &position, sizeof(position));
    memcpy((unsigned char *)input_manager + state->cursor_rect_offset,
           &cursor_rect, sizeof(cursor_rect));
    if (initialize_controller) {
        memcpy((unsigned char *)input_manager +
                   state->cursor_using_controller_offset,
               &using_controller_value, sizeof(using_controller_value));
    }
    state->owner->api.field_get_value(input_manager,
                                      state->cursor_position_field,
                                      &verify_position);
    state->owner->api.field_get_value(input_manager, state->cursor_rect_field,
                                      &verify_rect);
    if (fabsf(verify_position.x - position.x) > 0.001f ||
        fabsf(verify_position.y - position.y) > 0.001f ||
        fabsf(verify_rect.x - cursor_rect.x) > 0.001f ||
        fabsf(verify_rect.y - cursor_rect.y) > 0.001f ||
        fabsf(verify_rect.width - cursor_rect.width) > 0.001f ||
        fabsf(verify_rect.height - cursor_rect.height) > 0.001f)
        return 0;
    if (initialize_controller &&
        (!snap_read_bool(owner, owner->using_controller_method,
                         input_manager, &using_controller) ||
         !using_controller))
        return 0;
    state->live_input_manager = input_manager;
    state->live_cursor_x = position.x;
    state->live_cursor_y = position.y;
    state->live_cursor_rect_x = cursor_rect.x;
    state->live_cursor_rect_y = cursor_rect.y;
    state->live_cursor_rect_width = cursor_rect.width;
    state->live_cursor_rect_height = cursor_rect.height;
    state->live_cursor_valid = 1;
    return 1;
}

/* NPC action rows are narrow text buttons.  Keep the logical mouse point
 * inside the selected Button, but anchor the visible cursor at its right side
 * so it does not sit over the label.  The cursor size and live surface width
 * come from the owner contract; no fixed 640x480 or absolute menu coordinate
 * is used. */
static int snap_write_choice_cursor(
    dfu_ui_snap *state, const dfu_osk_ui_pointer_contract *contract,
    const dfu_ui_snap_rect *rect, int initialize_controller)
{
    void *input_manager;
    snap_vector2 position;
    snap_rect_value cursor_rect;
    snap_vector2 verify_position;
    snap_rect_value verify_rect;
    int32_t width;
    int32_t height;
    float right_inside;
    float cursor_x;

    if (!state || !contract || !rect ||
        !snap_write_cursor(state, contract, rect, initialize_controller) ||
        !state->live_input_manager || !state->owner->api.field_get_value)
        return 0;
    input_manager = state->live_input_manager;
    if (!snap_read_i32_field(state->owner, input_manager,
                             state->cursor_width_field, &width) ||
        !snap_read_i32_field(state->owner, input_manager,
                             state->cursor_height_field, &height) ||
        width <= 0 || height <= 0)
        return 0;

    /* Prefer an icon-sized inset from the right edge.  If a future owner
     * theme supplies a Button narrower than the cursor, retain an in-button
     * logical point so A still activates the semantic Button. */
    cursor_x = rect->x + rect->width - (float)width -
               DFU_UI_SNAP_CURSOR_CHOICE_MARGIN;
    right_inside = rect->x + rect->width - 1.0f;
    if (cursor_x < rect->x)
        cursor_x = right_inside;
    if (cursor_x > right_inside)
        cursor_x = right_inside;
    if (cursor_x < 0.0f)
        cursor_x = 0.0f;
    if (cursor_x > (float)contract->surface_width - 1.0f)
        cursor_x = (float)contract->surface_width - 1.0f;

    position.x = cursor_x;
    position.y = state->live_cursor_y;
    cursor_rect.x = cursor_x;
    cursor_rect.y = state->live_cursor_rect_y;
    cursor_rect.width = (float)width;
    cursor_rect.height = (float)height;
    memcpy((unsigned char *)input_manager + state->cursor_position_offset,
           &position, sizeof(position));
    memcpy((unsigned char *)input_manager + state->cursor_rect_offset,
           &cursor_rect, sizeof(cursor_rect));
    state->owner->api.field_get_value(input_manager,
                                      state->cursor_position_field,
                                      &verify_position);
    state->owner->api.field_get_value(input_manager, state->cursor_rect_field,
                                      &verify_rect);
    if (fabsf(verify_position.x - position.x) > 0.001f ||
        fabsf(verify_position.y - position.y) > 0.001f ||
        fabsf(verify_rect.x - cursor_rect.x) > 0.001f ||
        fabsf(verify_rect.y - cursor_rect.y) > 0.001f ||
        fabsf(verify_rect.width - cursor_rect.width) > 0.001f ||
        fabsf(verify_rect.height - cursor_rect.height) > 0.001f)
        return 0;
    state->live_cursor_x = position.x;
    state->live_cursor_y = position.y;
    state->live_cursor_rect_x = cursor_rect.x;
    state->live_cursor_rect_y = cursor_rect.y;
    state->live_cursor_rect_width = cursor_rect.width;
    state->live_cursor_rect_height = cursor_rect.height;
    state->live_cursor_valid = 1;
    return 1;
}

static void snap_inventory_forget_selection(dfu_ui_snap *state)
{
    if (!state)
        return;
    state->inventory_category_index_valid = 0;
    state->inventory_action_index_valid = 0;
    state->inventory_selection_kind = SNAP_INVENTORY_SELECTION_NONE;
    state->inventory_pointer_owned = 0;
}

static int snap_inventory_fields_ready(const dfu_ui_snap *state)
{
    if (!state || !state->inventory_window_class ||
        !state->inventory_selected_tab_field ||
        !state->inventory_selected_action_field ||
        !state->inventory_select_action_method ||
        !state->component_trigger_mouse_click_method ||
        !state->component_enabled_method ||
        !state->component_rectangle_method || !state->owner ||
        !state->owner->api.field_get_value)
        return 0;
    for (size_t index = 0;
         index < DFU_UI_SNAP_INVENTORY_CATEGORY_COUNT; ++index) {
        if (!state->inventory_category_button_fields[index])
            return 0;
    }
    for (size_t index = 0;
         index < DFU_UI_SNAP_INVENTORY_ACTION_COUNT; ++index) {
        if (!state->inventory_action_button_fields[index])
            return 0;
    }
    return 1;
}

static int snap_inventory_window(
    dfu_ui_snap *state, dfu_osk_ui_pointer_contract *contract,
    void **window, void **panel, dfu_ui_snap_rect *usable)
{
    int active;

    if (!state || !state->controller_mode || !state->owner || !contract ||
        !window || !panel || !usable || !snap_resolve(state) ||
        !state->inventory_window_class ||
        !state->owner->api.object_get_class ||
        !snap_get_ui_pointer_contract(state, contract) ||
        !snap_active_window(state, contract, window, panel, usable, &active) ||
        !active || !*window || state->owner->api.object_get_class(*window) !=
                          state->inventory_window_class)
        return 0;
    return 1;
}

static int snap_inventory_style_kind(const dfu_ui_snap *state, void *window)
{
    void *klass;

    if (!state || !window || !state->owner ||
        !state->owner->api.object_get_class)
        return SNAP_INVENTORY_OWNER_NONE;
    klass = state->owner->api.object_get_class(window);
    if (klass && state->inventory_window_class &&
        klass == state->inventory_window_class)
        return SNAP_INVENTORY_OWNER_GENERAL;
    if (klass && state->item_maker_window_class &&
        klass == state->item_maker_window_class)
        return SNAP_INVENTORY_OWNER_ITEM_MAKER;
    return SNAP_INVENTORY_OWNER_NONE;
}

static int snap_inventory_style_window(
    dfu_ui_snap *state, dfu_osk_ui_pointer_contract *contract,
    void **window, void **panel, dfu_ui_snap_rect *usable, int *owner_kind)
{
    int active;
    int kind;

    if (!state || !state->controller_mode || !state->owner || !contract ||
        !window || !panel || !usable || !owner_kind || !snap_resolve(state) ||
        !state->owner->api.object_get_class ||
        !snap_get_ui_pointer_contract(state, contract) ||
        !snap_active_window(state, contract, window, panel, usable, &active) ||
        !active || !*window)
        return 0;
    kind = snap_inventory_style_kind(state, *window);
    if (kind == SNAP_INVENTORY_OWNER_NONE)
        return 0;
    *owner_kind = kind;
    return 1;
}

static void *snap_inventory_style_tab_field(const dfu_ui_snap *state,
                                            int owner_kind)
{
    if (!state)
        return NULL;
    return owner_kind == SNAP_INVENTORY_OWNER_ITEM_MAKER
               ? state->item_maker_selected_tab_field
               : state->inventory_selected_tab_field;
}

static void *snap_inventory_style_scroller_field(const dfu_ui_snap *state,
                                                 int owner_kind)
{
    if (!state)
        return NULL;
    return owner_kind == SNAP_INVENTORY_OWNER_ITEM_MAKER
               ? state->item_maker_item_scroller_field
               : state->inventory_local_scroller_field;
}

static void *snap_inventory_style_category_field(const dfu_ui_snap *state,
                                                  int owner_kind,
                                                  int index)
{
    if (!state || index < 0 ||
        index >= (int)DFU_UI_SNAP_INVENTORY_CATEGORY_COUNT)
        return NULL;
    return owner_kind == SNAP_INVENTORY_OWNER_ITEM_MAKER
               ? state->item_maker_category_button_fields[index]
               : state->inventory_category_button_fields[index];
}

static int snap_inventory_category_fields_ready(const dfu_ui_snap *state,
                                                int owner_kind)
{
    if (!state || (owner_kind != SNAP_INVENTORY_OWNER_GENERAL &&
                   owner_kind != SNAP_INVENTORY_OWNER_ITEM_MAKER) ||
        !snap_inventory_style_tab_field(state, owner_kind) ||
        !snap_inventory_style_scroller_field(state, owner_kind) ||
        !state->component_trigger_mouse_click_method ||
        !state->component_enabled_method ||
        !state->component_rectangle_method || !state->owner ||
        !state->owner->api.field_get_value)
        return 0;
    if (owner_kind == SNAP_INVENTORY_OWNER_ITEM_MAKER &&
        !state->item_maker_select_tab_method)
        return 0;
    for (size_t index = 0;
         index < DFU_UI_SNAP_INVENTORY_CATEGORY_COUNT; ++index) {
        if (!snap_inventory_style_category_field(state, owner_kind,
                                                 (int)index))
            return 0;
    }
    return 1;
}

static void *snap_inventory_button_from_field(dfu_ui_snap *state,
                                              void *window, void *field)
{
    void *button = NULL;

    if (!state || !state->owner || !window || !field ||
        !state->owner->api.field_get_value)
        return NULL;
    state->owner->api.field_get_value(window, field, &button);
    return button;
}

static int snap_inventory_button_rect(dfu_ui_snap *state, void *button,
                                      const dfu_ui_snap_rect *usable,
                                      dfu_ui_snap_rect *rect)
{
    int enabled;
    dfu_ui_snap_rect raw;

    if (!state || !button || !usable || !rect ||
        !snap_component_is_button(state, button) ||
        !snap_read_bool(state->owner, state->component_enabled_method, button,
                        &enabled) ||
        !snap_read_rect(state->owner, state->component_rectangle_method, button,
                        &raw))
        return 0;
    return dfu_ui_snap_filter_rect(&raw, enabled, 1, usable, rect);
}

static int snap_trade_owner_window(
    dfu_ui_snap *state, dfu_osk_ui_pointer_contract *contract,
    void **window, void **panel, dfu_ui_snap_rect *usable)
{
    int active;

    if (!state || !state->controller_mode || !state->owner || !contract ||
        !window || !panel || !usable || !snap_resolve(state) ||
        !state->trade_window_class || !state->owner->api.object_get_class ||
        !snap_get_ui_pointer_contract(state, contract) ||
        !snap_active_window(state, contract, window, panel, usable, &active) ||
        !active || !*window || state->owner->api.object_get_class(*window) !=
                          state->trade_window_class)
        return 0;
    return 1;
}

static int snap_trade_window(
    dfu_ui_snap *state, dfu_osk_ui_pointer_contract *contract,
    void **window, void **panel, dfu_ui_snap_rect *usable, int *mode)
{
    int32_t owner_mode;

    if (!mode || !snap_trade_owner_window(state, contract, window, panel,
                                          usable) ||
        !state->trade_window_mode_method ||
        !snap_read_i32(state->owner, state->trade_window_mode_method, *window,
                       &owner_mode) ||
        !snap_trade_mode_supports_category(owner_mode))
        return 0;
    *mode = owner_mode;
    return 1;
}

static void snap_trade_forget_window(dfu_ui_snap *state)
{
    if (!state)
        return;
    state->trade_window = NULL;
    state->trade_mode = 0;
    state->trade_mode_valid = 0;
}

static void snap_trade_clear_active_window(dfu_ui_snap *state)
{
    if (!state || !state->trade_window)
        return;
    if (state->active_window == state->trade_window) {
        snap_exit_list_mode(state);
        snap_clear_selection(state);
        state->active_window = NULL;
        snap_stop_repeat(state);
    }
    snap_trade_forget_window(state);
}

static void snap_trade_observe_window(dfu_ui_snap *state)
{
    dfu_osk_ui_pointer_contract contract;
    dfu_ui_snap_rect usable;
    void *window = NULL;
    void *panel = NULL;
    int mode;

    if (!state || !state->controller_mode || !state->owner ||
        dfu_osk_is_visible(state->owner))
        return;
    if (!snap_trade_window(state, &contract, &window, &panel, &usable,
                           &mode)) {
        /* Keep trade_owned_mask alive after a synchronous SELL/REPAIR modal
         * transition so the source shoulder release cannot reach the new
         * owner.  Only the targeted SELL/REPAIR owner itself is forgotten. */
        snap_trade_clear_active_window(state);
        return;
    }
    (void)panel;
    (void)usable;
    if (state->trade_window == window && state->trade_mode_valid &&
        state->trade_mode == mode)
        return;
    if (state->trade_window != window || !state->trade_mode_valid ||
        state->trade_mode != mode) {
        if (state->active_window != window) {
            state->active_window = window;
            snap_exit_list_mode(state);
            snap_clear_selection(state);
            snap_stop_repeat(state);
        } else if (state->trade_window && state->trade_mode != mode) {
            /* A future owner may reuse the same managed object while changing
             * mode.  Treat that as a new scoped merchant owner too. */
            snap_exit_list_mode(state);
            snap_clear_selection(state);
            snap_stop_repeat(state);
        }
        state->trade_window = window;
        state->trade_mode = mode;
        state->trade_mode_valid = 1;
        /* A shoulder level carried across owner/mode entry is not a fresh
         * edge.  Preserve it as a release fence for the new owner. */
        state->trade_owned_mask |= state->trade_level_mask;
    }
}

static int snap_trade_fields_ready(const dfu_ui_snap *state)
{
    if (!state || !state->trade_window_class ||
        !state->trade_window_mode_method || !state->trade_select_button_field ||
        !state->trade_steal_button_field ||
        !state->trade_mode_action_button_field ||
        !state->trade_clear_button_field ||
        !state->inventory_selected_tab_field ||
        !state->component_trigger_mouse_click_method ||
        !state->component_enabled_method ||
        !state->component_rectangle_method || !state->owner ||
        !state->owner->api.field_get_value)
        return 0;
    for (size_t index = 0;
         index < DFU_UI_SNAP_INVENTORY_CATEGORY_COUNT; ++index) {
        if (!state->inventory_category_button_fields[index])
            return 0;
    }
    return 1;
}

static int snap_trade_category_fields_ready(const dfu_ui_snap *state)
{
    if (!state || !state->trade_window_class ||
        !state->trade_window_mode_method || !state->inventory_selected_tab_field ||
        !state->component_trigger_mouse_click_method ||
        !state->component_enabled_method ||
        !state->component_rectangle_method || !state->owner ||
        !state->owner->api.field_get_value)
        return 0;
    for (size_t index = 0;
         index < DFU_UI_SNAP_INVENTORY_CATEGORY_COUNT; ++index) {
        if (!state->inventory_category_button_fields[index])
            return 0;
    }
    return 1;
}

static int snap_dispatch_trade_category(
    dfu_ui_snap *state, void *window,
    const dfu_osk_ui_pointer_contract *contract,
    const dfu_ui_snap_rect *usable, int next)
{
    int32_t current_index;
    int target_index;
    void *button;
    dfu_ui_snap_rect button_rect;
    dfu_osk_ui_pointer_contract refreshed_contract;
    dfu_ui_snap_rect refreshed_usable;
    void *refreshed_window = NULL;
    void *refreshed_panel = NULL;
    int refreshed_mode;

    if (!state || !window || !contract || !usable ||
        !state->inventory_selected_tab_field ||
        !snap_read_i32_field(state->owner, window,
                             state->inventory_selected_tab_field,
                             &current_index) ||
        current_index < 0 ||
        current_index >= (int32_t)DFU_UI_SNAP_INVENTORY_CATEGORY_COUNT) {
        snap_clear_selection(state);
        return 0;
    }
    target_index = next
        ? (current_index + 1) % (int)DFU_UI_SNAP_INVENTORY_CATEGORY_COUNT
        : (current_index + (int)DFU_UI_SNAP_INVENTORY_CATEGORY_COUNT - 1) %
              (int)DFU_UI_SNAP_INVENTORY_CATEGORY_COUNT;
    button = snap_inventory_button_from_field(
        state, window, state->inventory_category_button_fields[target_index]);
    if (!button ||
        !snap_inventory_button_rect(state, button, usable, &button_rect) ||
        !snap_trigger_inventory_button(state, button) ||
        !snap_read_i32_field(state->owner, window,
                             state->inventory_selected_tab_field,
                             &current_index) ||
        current_index != target_index) {
        snap_clear_selection(state);
        return 0;
    }

    /* The inherited owner callback has already changed the tab and rebuilt
     * the local item list.  Re-read that exact owner hierarchy and make the
     * first valid visual item cell the new logical origin.  This is a native
     * selection/cursor handoff only: no synthetic item click is generated and
     * an empty category remains a harmless consumed edge. */
    if (!snap_trade_window(state, &refreshed_contract, &refreshed_window,
                           &refreshed_panel, &refreshed_usable,
                           &refreshed_mode) ||
        refreshed_window != window || !state->trade_mode_valid ||
        refreshed_mode != state->trade_mode) {
        snap_clear_selection(state);
        return 1;
    }
    {
        void *item_button = NULL;
        int item_index = -1;
        int populated = 0;

        if (snap_inventory_first_local_item(
                state, refreshed_window, refreshed_panel, &refreshed_usable,
                &item_button, &item_index, &populated)) {
            int selected = snap_select_inventory_button(
                state, refreshed_window, &refreshed_contract,
                &refreshed_usable, item_button,
                populated ? SNAP_INVENTORY_SELECTION_ITEM
                          : SNAP_INVENTORY_SELECTION_EMPTY_ITEM,
                item_index);
            if (!selected)
                snap_clear_selection(state);
            return 1;
        }
    }
    /* Never restore the category as a false item target.  If the owner slot
     * hierarchy is temporarily unreflectable, consume the shoulder and let
     * the next explicit controller transition retry the rebuild. */
    snap_clear_selection(state);
    return 1;
}

static int snap_dispatch_trade_action(
    dfu_ui_snap *state, void *window,
    const dfu_osk_ui_pointer_contract *contract,
    const dfu_ui_snap_rect *usable, unsigned button, int mode)
{
    void *field;
    void *action_button;
    dfu_ui_snap_rect action_rect;

    if (!state || !window || !contract || !usable ||
        !snap_trade_mode_supports_actions(mode))
        return 0;
    /* Preserve the owner's deliberate lower-panel order.  BUY exposes BUY
     * before STEAL; IDENTIFY exposes CLEAR before IDENTIFY.  SELL/REPAIR
     * retain the already-qualified CLEAR/MODE-ACTION pairing. */
    switch (mode) {
    case DFU_UI_SNAP_TRADE_MODE_BUY:
        field = button == DFU_UI_SNAP_BUTTON_R1
                    ? state->trade_mode_action_button_field
                    : state->trade_steal_button_field;
        break;
    case DFU_UI_SNAP_TRADE_MODE_IDENTIFY:
        field = button == DFU_UI_SNAP_BUTTON_R1
                    ? state->trade_clear_button_field
                    : state->trade_mode_action_button_field;
        break;
    case DFU_UI_SNAP_TRADE_MODE_SELL:
    case DFU_UI_SNAP_TRADE_MODE_REPAIR:
        field = button == DFU_UI_SNAP_BUTTON_R1
                    ? state->trade_clear_button_field
                    : state->trade_mode_action_button_field;
        break;
    default:
        return 0;
    }
    action_button = snap_inventory_button_from_field(state, window, field);
    if (!action_button ||
        !snap_inventory_button_rect(state, action_button, usable,
                                    &action_rect))
        return 0;
    /* This is the exact owner Button callback boundary.  ModeActionButton
     * retains BUY/SELL/REPAIR/IDENTIFY owner validation and popup behavior,
     * stealButton retains DoSteal, and clearButton retains the owner's
     * ClearSelectedItems and Refresh behavior. */
    return snap_trigger_inventory_button(state, action_button);
}

static int snap_trigger_inventory_button(dfu_ui_snap *state, void *button)
{
    int ok;

    if (!state || !button || !state->owner ||
        !state->component_trigger_mouse_click_method)
        return 0;
    (void)snap_invoke(state->owner,
                      state->component_trigger_mouse_click_method, button,
                      NULL, &ok);
    return ok;
}

static int snap_select_inventory_button(
    dfu_ui_snap *state, void *window,
    const dfu_osk_ui_pointer_contract *contract,
    const dfu_ui_snap_rect *usable, void *button, int selection_kind,
    int index)
{
    dfu_ui_snap_rect rect;

    if (!state || !window || !contract || !usable || !button ||
        (selection_kind != SNAP_INVENTORY_SELECTION_CATEGORY &&
         selection_kind != SNAP_INVENTORY_SELECTION_ACTION &&
         selection_kind != SNAP_INVENTORY_SELECTION_ITEM &&
         selection_kind != SNAP_INVENTORY_SELECTION_EMPTY_ITEM) ||
        !snap_inventory_button_rect(state, button, usable, &rect))
        return 0;
    snap_exit_list_mode(state);
    snap_clear_selection(state);
    if (!snap_write_cursor(state, contract, &rect, 1) ||
        !dfu_ui_snap_cursor_for_rect(&rect, contract->surface_width,
                                     contract->surface_height,
                                     &state->selected_cursor_x,
                                     &state->selected_cursor_y)) {
        snap_clear_selection(state);
        return 0;
    }
    state->active_window = window;
    state->inventory_window = window;
    state->selected_identity = (uintptr_t)button;
    state->selected_listbox = NULL;
    state->selected_list_index = -1;
    state->selected_is_list_row = 0;
    state->inventory_selection_kind = selection_kind;
    state->inventory_pointer_owned = 0;
    if (selection_kind == SNAP_INVENTORY_SELECTION_CATEGORY) {
        state->inventory_category_index = index;
        state->inventory_category_index_valid = 1;
    } else if (selection_kind == SNAP_INVENTORY_SELECTION_ACTION) {
        state->inventory_action_index = index;
        state->inventory_action_index_valid = 1;
    }
    return 1;
}

static int snap_inventory_first_scroller_item(
    dfu_ui_snap *state, void *window, void *panel,
    const dfu_ui_snap_rect *usable, void *scroller_field,
    void **button_out, int *index_out, int *populated_out)
{
    void *scroller = NULL;
    void *items = NULL;
    void *items_class;
    void *items_count_method;
    dfu_ui_snap_rect scroller_rect;
    snap_walk walk;
    int32_t item_count;
    int32_t best_tag = INT32_MAX;
    void *best_button = NULL;

    if (!state || !window || !panel || !usable || !scroller_field ||
        !button_out || !index_out || !populated_out || !state->owner ||
        !state->inventory_item_scroller_items_field ||
        !state->owner->api.object_get_class ||
        !state->owner->api.class_get_method_from_name)
        return 0;
    state->owner->api.field_get_value(
        window, scroller_field, &scroller);
    if (!scroller || (state->inventory_item_scroller_class &&
                      state->owner->api.object_get_class(scroller) !=
                          state->inventory_item_scroller_class) ||
        !snap_read_rect(state->owner, state->component_rectangle_method,
                        scroller, &scroller_rect))
        return 0;
    state->owner->api.field_get_value(
        scroller, state->inventory_item_scroller_items_field, &items);
    if (!items)
        return 0;
    items_class = state->owner->api.object_get_class(items);
    if (!items_class)
        return 0;
    items_count_method = state->owner->api.class_get_method_from_name(
        items_class, "get_Count", 0);
    if (!items_count_method ||
        !snap_read_i32(state->owner, items_count_method, items, &item_count) ||
        item_count < 0 || (uint32_t)item_count > DFU_UI_SNAP_MAX_COMPONENTS)
        return 0;

    memset(&walk, 0, sizeof(walk));
    snap_collect_panel(state, panel, usable, 0, &walk);
    if (walk.overflow)
        return 0;
    for (size_t target_index = 0; target_index < walk.target_count;
         ++target_index) {
        void *button = (void *)(uintptr_t)walk.targets[target_index].identity;
        int32_t tag;
        float left = scroller_rect.x + 8.0f;
        float right = scroller_rect.x + scroller_rect.width;

        if (walk.metadata[target_index].is_list_row ||
            !snap_component_is_button(state, button) ||
            !state->component_tag_method ||
            !snap_read_i32(state->owner, state->component_tag_method, button,
                           &tag) ||
            tag < 0 || tag >= 16 ||
            (item_count > 0 && tag >= item_count) ||
            (item_count == 0 && tag != 0) ||
            walk.targets[target_index].rect.x < left ||
            walk.targets[target_index].rect.x >= right ||
            walk.targets[target_index].rect.x +
                    walk.targets[target_index].rect.width >
                right + 0.01f ||
            walk.targets[target_index].rect.y < scroller_rect.y ||
            walk.targets[target_index].rect.y >=
                scroller_rect.y + scroller_rect.height)
            continue;
        if (tag < best_tag) {
            best_tag = tag;
            best_button = button;
        }
    }
    if (!best_button)
        return 0;
    *button_out = best_button;
    *index_out = best_tag;
    *populated_out = item_count > 0;
    return 1;
}

static int snap_inventory_first_local_item(
    dfu_ui_snap *state, void *window, void *panel,
    const dfu_ui_snap_rect *usable, void **button_out, int *index_out,
    int *populated_out)
{
    if (!state)
        return 0;
    return snap_inventory_first_scroller_item(
        state, window, panel, usable, state->inventory_local_scroller_field,
        button_out, index_out, populated_out);
}

static int snap_inventory_owner_action_index(dfu_ui_snap *state, void *window,
                                             int *index)
{
    int32_t selected_action;

    if (!state || !window || !index || !state->inventory_selected_action_field ||
        !snap_read_i32_field(state->owner, window,
                             state->inventory_selected_action_field,
                             &selected_action))
        return 0;
    /* ActionModes.Info/Equip/Remove/Use are 0..3 in the owner.  Wagon and
     * Gold are separate callbacks, so only an actively selected exceptional
     * native target can represent either endpoint of the six-control ring. */
    switch (selected_action) {
    case 0:
        *index = 1;
        return 1;
    case 1:
        *index = 2;
        return 1;
    case 2:
        *index = 3;
        return 1;
    case 3:
        *index = 4;
        return 1;
    default:
        *index = 1;
        return 1;
    }
}

static void snap_inventory_clear_exceptional_action_target(
    dfu_ui_snap *state)
{
    if (!state ||
        state->inventory_selection_kind != SNAP_INVENTORY_SELECTION_ACTION)
        return;
    state->selected_identity = 0;
    state->selected_listbox = NULL;
    state->selected_list_index = -1;
    state->selected_is_list_row = 0;
    state->inventory_action_index_valid = 0;
    state->inventory_selection_kind = SNAP_INVENTORY_SELECTION_NONE;
    state->inventory_pointer_owned = 0;
}

static int snap_select_inventory_owner_action_mode(dfu_ui_snap *state,
                                                   void *window,
                                                   int target_index)
{
    int32_t owner_action;
    int32_t verify_action;
    void *parameters[1];
    int ok;

    if (!state || !window || target_index < 1 || target_index > 4 ||
        !state->inventory_select_action_method ||
        !state->inventory_selected_action_field)
        return 0;
    owner_action = target_index - 1;
    parameters[0] = &owner_action;
    (void)snap_invoke(state->owner, state->inventory_select_action_method,
                      window, parameters, &ok);
    if (!ok ||
        !snap_read_i32_field(state->owner, window,
                             state->inventory_selected_action_field,
                             &verify_action) ||
        verify_action != owner_action)
        return 0;

    /* The owner mode and selected texture are now authoritative.  Preserve
     * an existing item/category target, but discard a prior Wagon/Gold Button
     * identity so no persistent Button/delegate context survives the mode
     * transition. */
    snap_inventory_clear_exceptional_action_target(state);
    return 1;
}

static int snap_dispatch_inventory_style_category(
    dfu_ui_snap *state, void *window,
    const dfu_osk_ui_pointer_contract *contract,
    const dfu_ui_snap_rect *usable, int next, int owner_kind)
{
    int32_t current_index;
    int target_index;
    void *button;
    void *refreshed_window = NULL;
    void *refreshed_panel = NULL;
    dfu_ui_snap_rect button_rect;
    dfu_ui_snap_rect refreshed_usable;
    dfu_osk_ui_pointer_contract refreshed_contract;
    int refreshed_kind = SNAP_INVENTORY_OWNER_NONE;
    int selected;
    int32_t refreshed_index;
    void *tab_field;
    void *scroller_field;

    if (!state || !window || !contract || !usable ||
        !snap_inventory_category_fields_ready(state, owner_kind) ||
        !state->owner ||
        !(tab_field = snap_inventory_style_tab_field(state, owner_kind)) ||
        !(scroller_field = snap_inventory_style_scroller_field(state,
                                                                 owner_kind)) ||
        !snap_read_i32_field(state->owner, window,
                             tab_field, &current_index) ||
        current_index < 0 ||
        current_index >= (int32_t)DFU_UI_SNAP_INVENTORY_CATEGORY_COUNT) {
        snap_clear_selection(state);
        return 0;
    }
    target_index = next
        ? (current_index + 1) % (int)DFU_UI_SNAP_INVENTORY_CATEGORY_COUNT
        : (current_index + (int)DFU_UI_SNAP_INVENTORY_CATEGORY_COUNT - 1) %
              (int)DFU_UI_SNAP_INVENTORY_CATEGORY_COUNT;
    button = snap_inventory_button_from_field(
        state, window,
        snap_inventory_style_category_field(state, owner_kind, target_index));
    if (!button ||
        !snap_inventory_button_rect(state, button, usable, &button_rect) ||
        !snap_trigger_inventory_button(state, button) ||
        !snap_read_i32_field(state->owner, window,
                             tab_field,
                             &current_index) ||
        current_index != target_index) {
        snap_clear_selection(state);
        return 0;
    }

    /* Re-read the active owner after SelectTabPage() has synchronously rebuilt
     * the item list.  ItemListScroller keeps reusable Button slots alive even
     * when Items.Count is zero, so an empty category is represented by its
     * first visual empty cell rather than by the category tab. */
    if (!snap_inventory_style_window(state, &refreshed_contract,
                                     &refreshed_window, &refreshed_panel,
                                     &refreshed_usable, &refreshed_kind) ||
        refreshed_window != window || refreshed_kind != owner_kind ||
        !(tab_field = snap_inventory_style_tab_field(state, refreshed_kind)) ||
        !snap_read_i32_field(state->owner, refreshed_window, tab_field,
                             &refreshed_index) ||
        refreshed_index != target_index) {
        snap_clear_selection(state);
        return 1;
    }
    {
        void *item_button = NULL;
        int item_index = -1;
        int populated = 0;

        if (snap_inventory_first_scroller_item(
                state, refreshed_window, refreshed_panel, &refreshed_usable,
                scroller_field, &item_button, &item_index, &populated)) {
            selected = snap_select_inventory_button(
                state, refreshed_window, &refreshed_contract,
                &refreshed_usable, item_button,
                populated ? SNAP_INVENTORY_SELECTION_ITEM
                          : SNAP_INVENTORY_SELECTION_EMPTY_ITEM,
                item_index);
            if (selected)
                state->inventory_owner_kind = owner_kind;
            else
                snap_clear_selection(state);
            return 1;
        }
    }
    /* Never restore the category as a false item target.  If the live slot
     * hierarchy cannot be reflected, leave the edge consumed and let the next
     * explicit controller transition retry the exact owner rebuild. */
    snap_clear_selection(state);
    return 1;
}

static int snap_dispatch_inventory_action(
    dfu_ui_snap *state, void *window,
    const dfu_osk_ui_pointer_contract *contract,
    const dfu_ui_snap_rect *usable, int next)
{
    int current_index;
    int target_index;
    void *button = NULL;
    dfu_ui_snap_rect button_rect;

    if (!state || !window || !contract || !usable)
        return 0;
    if (state->inventory_window == window &&
        state->inventory_selection_kind == SNAP_INVENTORY_SELECTION_ACTION &&
        state->inventory_action_index_valid &&
        (state->inventory_action_index == 0 ||
         state->inventory_action_index == 5))
        current_index = state->inventory_action_index;
    else if (!snap_inventory_owner_action_index(state, window, &current_index))
        return 0;
    if (current_index < 0 ||
        current_index >= (int)DFU_UI_SNAP_INVENTORY_ACTION_COUNT)
        current_index = 0;
    target_index = next
        ? (current_index + 1) % (int)DFU_UI_SNAP_INVENTORY_ACTION_COUNT
        : (current_index + (int)DFU_UI_SNAP_INVENTORY_ACTION_COUNT - 1) %
              (int)DFU_UI_SNAP_INVENTORY_ACTION_COUNT;
    for (size_t attempt = 0;
         attempt < DFU_UI_SNAP_INVENTORY_ACTION_COUNT; ++attempt) {
        button = snap_inventory_button_from_field(
            state, window, state->inventory_action_button_fields[target_index]);
        if (button && snap_inventory_button_rect(state, button, usable,
                                                 &button_rect))
            break;
        target_index = next
            ? (target_index + 1) % (int)DFU_UI_SNAP_INVENTORY_ACTION_COUNT
            : (target_index + (int)DFU_UI_SNAP_INVENTORY_ACTION_COUNT - 1) %
                  (int)DFU_UI_SNAP_INVENTORY_ACTION_COUNT;
        button = NULL;
    }
    if (!button)
        return 0;
    /* Info/Equip/Remove/Use are persistent modes, not commands.  Invoke the
     * authentic lower-level owner transition directly: no Button click,
     * delegate, sound, cursor rewrite, or persistent Button identity. */
    if (target_index >= 1 && target_index <= 4)
        return snap_select_inventory_owner_action_mode(state, window,
                                                       target_index);

    /* Wagon and Gold have modal/immediate semantics and no selectedActionMode
     * value.  Retain their established short-lived Button target until A,
     * another shoulder, D-pad, or analog handoff. */
    return snap_select_inventory_button(
        state, window, contract, usable, button,
        SNAP_INVENTORY_SELECTION_ACTION, target_index);
}

static void snap_inventory_observe_window(dfu_ui_snap *state)
{
    dfu_osk_ui_pointer_contract contract;
    dfu_ui_snap_rect usable;
    void *window = NULL;
    void *panel = NULL;
    int owner_kind = SNAP_INVENTORY_OWNER_NONE;
    void *previous_window = NULL;

    if (!state || !state->controller_mode || !state->owner ||
        dfu_osk_is_visible(state->owner) ||
        !snap_inventory_style_window(state, &contract, &window, &panel,
                                     &usable, &owner_kind)) {
        if (state) {
            previous_window = state->inventory_window;
            if (previous_window && state->active_window == previous_window) {
                snap_exit_list_mode(state);
                snap_clear_selection(state);
                state->active_window = NULL;
                snap_stop_repeat(state);
            } else {
                snap_inventory_forget_selection(state);
            }
            state->inventory_window = NULL;
            state->inventory_owner_kind = SNAP_INVENTORY_OWNER_NONE;
        }
        return;
    }
    (void)panel;
    (void)usable;
    if (state->inventory_window == window &&
        state->inventory_owner_kind == owner_kind)
        return;
    if (state->active_window != window ||
        state->inventory_owner_kind != owner_kind) {
        state->active_window = window;
        snap_exit_list_mode(state);
        snap_clear_selection(state);
        state->repeat_active = 0;
        state->repeat_next_ns = 0;
    } else {
        snap_inventory_forget_selection(state);
    }
    state->inventory_window = window;
    state->inventory_owner_kind = owner_kind;
    /* A shoulder held before the inventory window became TopWindow must not
     * create a shortcut edge on entry. */
    state->inventory_owned_mask |= state->inventory_level_mask;
}

int dfu_ui_snap_handle_inventory_button(dfu_ui_snap *state,
                                        unsigned button, int down)
{
    unsigned bit;
    int active;
    int owner_kind;

    if (!state ||
        (button != DFU_UI_SNAP_BUTTON_L1 &&
         button != DFU_UI_SNAP_BUTTON_R1 &&
         button != DFU_UI_SNAP_BUTTON_L2 &&
         button != DFU_UI_SNAP_BUTTON_R2))
        return 0;
    bit = 1u << button;
    snap_inventory_observe_window(state);
    owner_kind = state->inventory_owner_kind;
    if (owner_kind == SNAP_INVENTORY_OWNER_ITEM_MAKER &&
        (button == DFU_UI_SNAP_BUTTON_R1 ||
         button == DFU_UI_SNAP_BUTTON_R2))
        return 0;
    if ((state->inventory_owned_mask & bit) != 0u) {
        if (!down) {
            state->inventory_owned_mask &= ~bit;
            state->inventory_level_mask &= ~bit;
        }
        return 1;
    }
    if (!down) {
        state->inventory_level_mask &= ~bit;
        return 0;
    }
    /* The exact owner window is the input boundary.  Field resolution is
     * required to dispatch a selection, but a transiently incomplete field
     * contract must not leak a shoulder into the owner's Wagon/Gold hotkeys. */
    active = state->inventory_window != NULL;
    if ((state->inventory_level_mask & bit) != 0u)
        return active;
    state->inventory_level_mask |= bit;
    if (!active)
        return 0;

    /* Claim the full physical edge before dispatch.  A missing or disabled
     * owner target cannot leak this shoulder into gameplay while the exact
     * inventory window is active. */
    state->inventory_owned_mask |= bit;
    if (button == DFU_UI_SNAP_BUTTON_L1 ||
        button == DFU_UI_SNAP_BUTTON_L2) {
        dfu_osk_ui_pointer_contract contract;
        dfu_ui_snap_rect usable;
        void *window = NULL;
        void *panel = NULL;
        int next = button == DFU_UI_SNAP_BUTTON_L2;

        if (snap_inventory_category_fields_ready(state, owner_kind) &&
            snap_inventory_style_window(state, &contract, &window, &panel,
                                        &usable, &owner_kind) &&
            state->inventory_window == window)
            (void)snap_dispatch_inventory_style_category(
                state, window, &contract, &usable, next, owner_kind);
    } else {
        dfu_osk_ui_pointer_contract contract;
        dfu_ui_snap_rect usable;
        void *window = NULL;
        void *panel = NULL;
        int next = button == DFU_UI_SNAP_BUTTON_R1;

        if (snap_inventory_fields_ready(state) &&
            snap_inventory_window(state, &contract, &window, &panel, &usable))
            (void)snap_dispatch_inventory_action(
                state, window, &contract, &usable, next);
    }
    return 1;
}

int dfu_ui_snap_handle_trade_button(dfu_ui_snap *state, unsigned button,
                                    int down)
{
    unsigned bit;
    int active;
    int mode;

    if (!state ||
        (button != DFU_UI_SNAP_BUTTON_L1 &&
         button != DFU_UI_SNAP_BUTTON_R1 &&
         button != DFU_UI_SNAP_BUTTON_L2 &&
         button != DFU_UI_SNAP_BUTTON_R2))
        return 0;
    bit = 1u << button;
    snap_trade_observe_window(state);
    if ((state->trade_owned_mask & bit) != 0u) {
        if (!down) {
            state->trade_owned_mask &= ~bit;
            state->trade_level_mask &= ~bit;
        }
        return 1;
    }
    if ((button == DFU_UI_SNAP_BUTTON_R1 ||
         button == DFU_UI_SNAP_BUTTON_R2) &&
        !snap_trade_mode_supports_actions(state->trade_mode)) {
        if (!down)
            state->trade_level_mask &= ~bit;
        return 0;
    }
    if (!down) {
        state->trade_level_mask &= ~bit;
        return 0;
    }
    active = state->trade_window != NULL && state->trade_mode_valid;
    if ((state->trade_level_mask & bit) != 0u)
        return active;
    state->trade_level_mask |= bit;
    if (!active)
        return 0;

    /* Claim the entire physical edge before reflection/dispatch.  If an
     * exact owner field is temporarily unavailable, consuming the edge is
     * safer than allowing a SELL/REPAIR shoulder to leak into gameplay. */
    state->trade_owned_mask |= bit;

    {
        dfu_osk_ui_pointer_contract contract;
        dfu_ui_snap_rect usable;
        void *window = NULL;
        void *panel = NULL;

        if (!snap_trade_window(state, &contract, &window, &panel, &usable,
                               &mode) ||
            window != state->trade_window)
            return 1;
        (void)panel;
        mode = state->trade_mode;
        if (button == DFU_UI_SNAP_BUTTON_L1 ||
            button == DFU_UI_SNAP_BUTTON_L2) {
            if (!snap_trade_category_fields_ready(state))
                return 1;
            (void)snap_dispatch_trade_category(
                state, window, &contract, &usable,
                button == DFU_UI_SNAP_BUTTON_L2);
        } else {
            if (!snap_trade_fields_ready(state))
                return 1;
            (void)snap_dispatch_trade_action(
                state, window, &contract, &usable, button, mode);
            /* SELL/REPAIR ModeActionButton normally pushes a confirmation
             * owner synchronously.  Refresh the exact owner boundary now so
             * the source shoulder release remains fenced even before the
             * next managed frame observes the modal. */
            snap_trade_observe_window(state);
        }
    }
    return 1;
}

static int snap_listbox_scroll_to_top(dfu_ui_snap *state, void *listbox)
{
    int32_t current;

    if (!state || !state->owner || !listbox ||
        !state->listbox_scroll_index_method ||
        !state->listbox_scroll_up_method ||
        !snap_read_i32(state->owner, state->listbox_scroll_index_method,
                       listbox, &current) || current < 0)
        return 0;
    for (unsigned step = 0; current > 0 &&
                            step < DFU_UI_SNAP_CONVERSATION_MAX_SCROLL_STEPS;
         ++step) {
        int32_t next;
        int ok;

        (void)snap_invoke(state->owner, state->listbox_scroll_up_method,
                          listbox, NULL, &ok);
        if (!ok ||
            !snap_read_i32(state->owner, state->listbox_scroll_index_method,
                           listbox, &next) ||
            next < 0 || next >= current)
            return 0;
        current = next;
    }
    return current == 0;
}

static int snap_listbox_first_enabled_index(dfu_ui_snap *state, void *listbox,
                                            int32_t *index_out)
{
    dfu_osk *owner;
    void *items;
    void *items_class;
    void *items_count_method;
    void *items_item_method;
    int32_t count;
    int32_t selected_index;
    int ok;

    if (!state || !state->owner || !listbox || !index_out ||
        !state->listbox_list_items_method ||
        !state->owner->api.object_get_class ||
        !state->owner->api.class_get_method_from_name)
        return 0;
    owner = state->owner;
    items = snap_invoke(owner, state->listbox_list_items_method, listbox, NULL,
                        &ok);
    if (!ok || !items)
        return 0;
    items_class = owner->api.object_get_class(items);
    if (!items_class)
        return 0;
    items_count_method = owner->api.class_get_method_from_name(
        items_class, "get_Count", 0);
    items_item_method = owner->api.class_get_method_from_name(
        items_class, "get_Item", 1);
    if (!items_count_method || !items_item_method ||
        !snap_read_i32(owner, items_count_method, items, &count) || count < 0 ||
        (uint32_t)count > DFU_UI_SNAP_MAX_COMPONENTS ||
        !snap_read_i32(owner, state->listbox_selected_index_method, listbox,
                       &selected_index))
        return 0;
    *index_out = -1;
    /* SetListboxTopics() is the owner authority for the initial row.  In
     * particular, a child list intentionally selects row 1 because row 0 is
     * NavigationBack.  Use the current owner selection whenever it is valid;
     * only recover to the first enabled row when the owner has no valid
     * selection (for example, an empty or partially rebuilt list). */
    if (selected_index >= 0 && selected_index < count) {
        void *parameters[1];
        void *item;
        void *enabled_method;
        int enabled;

        parameters[0] = &selected_index;
        item = snap_invoke(owner, items_item_method, items, parameters, &ok);
        if (!ok || !item)
            return 0;
        enabled_method = snap_object_method(owner, item, "get_Enabled", 0);
        if (!enabled_method ||
            !snap_read_bool(owner, enabled_method, item, &enabled))
            return 0;
        if (enabled) {
            *index_out = selected_index;
            return 1;
        }
    }
    for (int32_t index = 0; index < count; ++index) {
        void *parameters[1];
        void *item;
        void *enabled_method;
        int enabled;

        parameters[0] = &index;
        item = snap_invoke(owner, items_item_method, items, parameters, &ok);
        if (!ok || !item)
            return 0;
        enabled_method = snap_object_method(owner, item, "get_Enabled", 0);
        if (!enabled_method || !snap_read_bool(owner, enabled_method, item,
                                               &enabled))
            return 0;
        if (enabled) {
            *index_out = index;
            break;
        }
    }
    return 1;
}

static int snap_listbox_item_identity_at(dfu_ui_snap *state, void *listbox,
                                         int32_t index,
                                         uintptr_t *identity_out)
{
    dfu_osk *owner;
    void *items;
    void *items_class;
    void *items_count_method;
    void *items_item_method;
    int32_t count;
    void *parameters[1];
    int ok;

    if (!state || !state->owner || !listbox || index < 0 || !identity_out ||
        !state->listbox_list_items_method ||
        !state->owner->api.object_get_class ||
        !state->owner->api.class_get_method_from_name)
        return 0;
    owner = state->owner;
    items = snap_invoke(owner, state->listbox_list_items_method, listbox, NULL,
                        &ok);
    if (!ok || !items)
        return 0;
    items_class = owner->api.object_get_class(items);
    if (!items_class)
        return 0;
    items_count_method = owner->api.class_get_method_from_name(
        items_class, "get_Count", 0);
    items_item_method = owner->api.class_get_method_from_name(
        items_class, "get_Item", 1);
    if (!items_count_method || !items_item_method ||
        !snap_read_i32(owner, items_count_method, items, &count) ||
        index >= count)
        return 0;
    parameters[0] = &index;
    items = snap_invoke(owner, items_item_method, items, parameters, &ok);
    if (!ok || !items)
        return 0;
    *identity_out = (uintptr_t)items;
    return 1;
}

static int snap_listbox_item_count(dfu_ui_snap *state, void *listbox,
                                   int32_t *count_out)
{
    dfu_osk *owner;
    void *items;
    void *items_class;
    void *items_count_method;
    int ok;

    if (!state || !state->owner || !listbox || !count_out ||
        !state->listbox_list_items_method ||
        !state->owner->api.object_get_class ||
        !state->owner->api.class_get_method_from_name)
        return 0;
    owner = state->owner;
    items = snap_invoke(owner, state->listbox_list_items_method, listbox, NULL,
                        &ok);
    if (!ok || !items)
        return 0;
    items_class = owner->api.object_get_class(items);
    if (!items_class)
        return 0;
    items_count_method = owner->api.class_get_method_from_name(
        items_class, "get_Count", 0);
    if (!items_count_method)
        return 0;
    return snap_read_i32(owner, items_count_method, items, count_out);
}

static int snap_get_navigation_contract(
    dfu_ui_snap *state, dfu_osk_ui_pointer_contract *contract)
{
    int width;
    int height;

    if (!state || !state->owner || !contract)
        return 0;
    if (dfu_osk_get_ui_pointer_contract(state->owner, contract))
        return 1;
    if (!dfu_osk_get_ui_surface_contract(state->owner, &width, &height) ||
        width <= 0 || height <= 0)
        return 0;
    contract->x = (float)width * 0.5f;
    contract->y = (float)height * 0.5f;
    contract->surface_width = width;
    contract->surface_height = height;
    return 1;
}

static unsigned snap_source_dpad_bit(dfu_ui_snap_direction direction)
{
    if (direction < DFU_UI_SNAP_UP || direction > DFU_UI_SNAP_RIGHT)
        return 0u;
    return DFU_UI_SNAP_DIRECTION_BIT(direction);
}

static int snap_npc_choice_owner_index(const dfu_ui_snap *state,
                                       void *klass)
{
    if (!state || !klass)
        return DFU_UI_SNAP_NPC_CHOICE_NONE;
    /* Witches is intentionally audited but remains owner-specific until its
     * summon/quest behavior receives its own physical qualification. */
    for (int index = 0;
         index < DFU_UI_SNAP_NPC_CHOICE_WITCHES; ++index) {
        if (state->npc_choice_window_classes[index] == klass)
            return index;
    }
    return DFU_UI_SNAP_NPC_CHOICE_NONE;
}

static int snap_npc_choice_window(
    dfu_ui_snap *state, dfu_osk_ui_pointer_contract *contract,
    void **window, void **panel, dfu_ui_snap_rect *usable, int *owner_index)
{
    int active;
    void *klass;

    if (!state || !contract || !window || !panel || !usable || !owner_index ||
        !state->owner || !state->owner->api.object_get_class ||
        !snap_resolve(state) || !snap_get_navigation_contract(state, contract) ||
        !snap_active_window(state, contract, window, panel, usable, &active) ||
        !active || !*window)
        return 0;
    klass = state->owner->api.object_get_class(*window);
    *owner_index = snap_npc_choice_owner_index(state, klass);
    return *owner_index != DFU_UI_SNAP_NPC_CHOICE_NONE;
}

static int snap_npc_choice_child_is_current(dfu_ui_snap *state)
{
    dfu_osk_ui_pointer_contract contract;
    dfu_ui_snap_rect usable;
    void *window = NULL;
    void *panel = NULL;
    void *previous = NULL;
    void *method;
    int active;
    int ok;

    if (!state || !state->npc_choice_window || !state->owner ||
        dfu_osk_is_visible(state->owner) ||
        !snap_get_navigation_contract(state, &contract) ||
        !snap_active_window(state, &contract, &window, &panel, &usable,
                            &active) ||
        !active || !window || window == state->npc_choice_window)
        return 0;
    method = snap_object_method(state->owner, window,
                                "get_PreviousWindow", 0);
    if (!method)
        return 0;
    previous = snap_invoke(state->owner, method, window, NULL, &ok);
    return ok && previous == state->npc_choice_window;
}

static int snap_npc_choice_button_from_field(dfu_ui_snap *state,
                                             void *window, int owner_index,
                                             void **button_out)
{
    void *button = NULL;

    if (!state || !window || !button_out ||
        owner_index < 0 ||
        owner_index >= DFU_UI_SNAP_NPC_CHOICE_WITCHES ||
        !state->npc_choice_talk_button_fields[owner_index] ||
        !state->owner || !state->owner->api.field_get_value)
        return 0;
    state->owner->api.field_get_value(
        window, state->npc_choice_talk_button_fields[owner_index], &button);
    if (!button || !snap_component_is_button(state, button))
        return 0;
    *button_out = button;
    return 1;
}

static int snap_npc_choice_commit_selection(
    dfu_ui_snap *state, void *window, int owner_index, void *button,
    const dfu_ui_snap_rect *usable,
    const dfu_osk_ui_pointer_contract *contract, int default_selection)
{
    dfu_ui_snap_rect rect;

    if (!state || !window || !button || !usable || !contract ||
        !snap_inventory_button_rect(state, button, usable, &rect) ||
        !snap_write_choice_cursor(state, contract, &rect, 1))
        return 0;
    snap_exit_list_mode(state);
    snap_clear_selection(state);
    state->active_window = window;
    state->selected_identity = (uintptr_t)button;
    state->selected_listbox = NULL;
    state->selected_list_index = -1;
    state->selected_is_list_row = 0;
    state->npc_choice_window = window;
    state->npc_choice_owner_index = owner_index;
    state->npc_choice_default_armed = default_selection != 0;
    state->npc_choice_pointer_owned = 0;
    state->npc_choice_saved_identity = (uintptr_t)button;
    state->selected_cursor_x = state->live_cursor_x;
    state->selected_cursor_y = state->live_cursor_y;
    return 1;
}

static int snap_npc_choice_restore_selection(
    dfu_ui_snap *state, void *window, int owner_index,
    void *panel, const dfu_ui_snap_rect *usable,
    const dfu_osk_ui_pointer_contract *contract)
{
    snap_walk walk;
    void *button;
    size_t target_index;

    if (!state || !window || !panel || !usable || !contract ||
        !state->npc_choice_saved_identity)
        return 0;
    memset(&walk, 0, sizeof(walk));
    snap_collect_panel(state, panel, usable, 0, &walk);
    if (walk.overflow)
        return 0;
    for (target_index = 0; target_index < walk.target_count;
         ++target_index) {
        if (!walk.metadata[target_index].is_list_row &&
            walk.targets[target_index].identity ==
                state->npc_choice_saved_identity)
            break;
    }
    if (target_index == walk.target_count)
        return 0;
    button = (void *)(uintptr_t)walk.targets[target_index].identity;
    if (!snap_npc_choice_commit_selection(state, window, owner_index, button,
                                          usable, contract, 0))
        return 0;
    state->npc_choice_default_armed = 0;
    return 1;
}

static void snap_npc_choice_observe_window(dfu_ui_snap *state)
{
    dfu_osk_ui_pointer_contract contract;
    dfu_ui_snap_rect usable;
    void *window = NULL;
    void *panel = NULL;
    void *button = NULL;
    dfu_ui_snap_rect button_rect;
    int owner_index;
    int entry;

    if (!state || !state->controller_mode || !state->owner ||
        dfu_osk_is_visible(state->owner) ||
        !snap_npc_choice_window(state, &contract, &window, &panel, &usable,
                                &owner_index)) {
        /* A popup child is a safe return path only when its inherited
         * PreviousWindow property names this exact parent.  Do not preserve
         * a stale TALK/service choice across an unrelated window or a closed
         * parent.  OSK visibility is intentionally transient and leaves the
         * parent session untouched. */
        if (state && state->npc_choice_window && state->owner &&
            !dfu_osk_is_visible(state->owner)) {
            if (snap_npc_choice_child_is_current(state)) {
                state->npc_choice_child_seen = 1;
            } else {
                if (state->active_window == state->npc_choice_window) {
                    snap_exit_list_mode(state);
                    snap_clear_selection(state);
                    state->active_window = NULL;
                    snap_stop_repeat(state);
                }
                state->npc_choice_window = NULL;
                state->npc_choice_talk_button = NULL;
                state->npc_choice_owner_index =
                    DFU_UI_SNAP_NPC_CHOICE_NONE;
                state->npc_choice_pointer_owned = 0;
                state->npc_choice_default_armed = 0;
                state->npc_choice_saved_identity = 0;
                state->npc_choice_child_seen = 0;
                state->npc_choice_room_focus_done = 0;
            }
        }
        return;
    }

    entry = state->npc_choice_window != window ||
            state->npc_choice_owner_index != owner_index;
    if (!entry) {
        if (state->npc_choice_child_seen) {
            state->npc_choice_child_seen = 0;
            /* A completed Room dialog starts a new room-input session when
             * the same tavern menu becomes topmost again. */
            state->npc_choice_room_focus_done = 0;
            state->active_window = window;
        }
        if (!state->npc_choice_pointer_owned &&
            state->selected_identity == 0 &&
            snap_npc_choice_restore_selection(state, window, owner_index,
                                              panel, &usable, &contract))
            return;
        return;
    }

    if (!snap_npc_choice_button_from_field(state, window, owner_index,
                                           &button) ||
        !snap_inventory_button_rect(state, button, &usable, &button_rect)) {
        state->npc_choice_window = NULL;
        state->npc_choice_owner_index = DFU_UI_SNAP_NPC_CHOICE_NONE;
        state->npc_choice_talk_button = NULL;
        state->npc_choice_default_armed = 0;
        state->npc_choice_saved_identity = 0;
        return;
    }
    state->npc_choice_window = window;
    state->npc_choice_owner_index = owner_index;
    state->npc_choice_talk_button = button;
    state->npc_choice_pointer_owned = 0;
    state->npc_choice_default_armed = 0;
    state->npc_choice_saved_identity = 0;
    state->npc_choice_room_focus_done = 0;
    if (state->active_window != window) {
        snap_exit_list_mode(state);
        snap_clear_selection(state);
        state->active_window = window;
        snap_stop_repeat(state);
    }
    /* A/D-pad levels present before this owner became active are carried
     * levels, not fresh controller choices. */
    if (state->input_down_mask & (1u << DFU_UI_SNAP_BUTTON_A))
        state->npc_choice_blocked_mask |= 1u << DFU_UI_SNAP_BUTTON_A;
    for (int direction = DFU_UI_SNAP_UP; direction <= DFU_UI_SNAP_RIGHT;
         ++direction) {
        unsigned source_bit = snap_source_dpad_bit(
            (dfu_ui_snap_direction)direction);

        if (source_bit && (state->input_down_mask & source_bit)) {
            state->npc_choice_blocked_dpad_mask |= 1u << direction;
            /* The fenced release never reaches snap_handle_button_once, so
             * retire ownership here; otherwise the next press of this
             * direction is swallowed as an already-owned level. */
            state->owned_dpad_mask &= ~(1u << (unsigned)direction);
            if (state->repeat_direction == (dfu_ui_snap_direction)direction)
                snap_stop_repeat(state);
        }
    }
    if (snap_npc_choice_commit_selection(state, window, owner_index, button,
                                         &usable, &contract, 1))
        state->npc_choice_default_armed = 1;
}

static void snap_npc_choice_note_cursor_moved(dfu_ui_snap *state)
{
    dfu_osk_ui_pointer_contract contract;
    dfu_ui_snap_rect usable;
    void *window = NULL;
    void *panel = NULL;
    int owner_index;

    if (!state || !state->controller_mode || !state->owner ||
        dfu_osk_is_visible(state->owner) ||
        !snap_npc_choice_window(state, &contract, &window, &panel, &usable,
                                &owner_index) ||
        state->npc_choice_window != window ||
        state->npc_choice_owner_index != owner_index)
        return;
    state->npc_choice_pointer_owned = 1;
    state->npc_choice_default_armed = 0;
    state->npc_choice_saved_identity = 0;
    snap_clear_selection(state);
    snap_stop_repeat(state);
}

static int snap_npc_choice_handle_a(dfu_ui_snap *state, int down)
{
    dfu_osk_ui_pointer_contract contract;
    dfu_ui_snap_rect usable;
    snap_walk walk;
    void *window = NULL;
    void *panel = NULL;
    void *button = NULL;
    int owner_index;
    int ok;

    if (!state || !state->owner)
        return 0;
    if (state->npc_choice_a_owned) {
        if (!down)
            state->npc_choice_a_owned = 0;
        return 1;
    }
    if (state->npc_choice_blocked_mask & (1u << DFU_UI_SNAP_BUTTON_A)) {
        if (!down)
            state->npc_choice_blocked_mask &=
                ~(1u << DFU_UI_SNAP_BUTTON_A);
        return 1;
    }
    if (!down || !state->controller_mode || dfu_osk_is_visible(state->owner))
        return 0;
    snap_npc_choice_observe_window(state);
    if (!snap_npc_choice_window(state, &contract, &window, &panel, &usable,
                                &owner_index) ||
        window != state->npc_choice_window ||
        state->npc_choice_pointer_owned ||
        !snap_owner_uses_controller_cursor(state) ||
        !state->selected_identity)
        return 0;
    memset(&walk, 0, sizeof(walk));
    snap_collect_panel(state, panel, &usable, 0, &walk);
    if (walk.overflow)
        return 0;
    for (size_t index = 0; index < walk.target_count; ++index) {
        if (!walk.metadata[index].is_list_row &&
            walk.targets[index].identity == state->selected_identity) {
            button = (void *)(uintptr_t)walk.targets[index].identity;
            break;
        }
    }
    if (!button || !snap_component_is_button(state, button))
        return 0;
    state->npc_choice_a_owned = 1;
    state->npc_choice_default_armed = 0;
    (void)snap_invoke(state->owner,
                      state->component_trigger_mouse_click_method, button,
                      NULL, &ok);
    if (ok && owner_index == DFU_UI_SNAP_NPC_CHOICE_TAVERN &&
        state->tavern_room_button_field &&
        state->owner->api.field_get_value) {
        void *room_button = NULL;

        state->owner->api.field_get_value(window,
                                          state->tavern_room_button_field,
                                          &room_button);
        if (room_button == button && !state->npc_choice_room_focus_done) {
            state->npc_choice_room_focus_done = 1;
            (void)dfu_osk_focus_numeric_input_message_box(state->owner);
        }
    }
#if DFU_UI_SNAP_PHASE45_STANDARD_LIST_RUNTIME == 1
    snap_standard_list_observe_window(state);
#else
    snap_phase44_food_list_observe_window(state);
#endif
    snap_observe_modal_window(state);
    return 1;
}

static int snap_listbox_index_enabled(dfu_ui_snap *state, void *listbox,
                                      int32_t index, int *enabled_out)
{
    uintptr_t identity;
    void *item;
    void *method;

    if (!enabled_out || !snap_listbox_item_identity_at(state, listbox, index,
                                                       &identity))
        return 0;
    item = (void *)(uintptr_t)identity;
    method = snap_object_method(state->owner, item, "get_Enabled", 0);
    return method && snap_read_bool(state->owner, method, item, enabled_out);
}

static int snap_listbox_last_enabled_index(dfu_ui_snap *state, void *listbox,
                                           int32_t *index_out)
{
    void *items;
    void *items_class;
    void *count_method;
    void *item_method;
    int32_t count;
    int ok;

    if (!state || !state->owner || !listbox || !index_out ||
        !state->listbox_list_items_method ||
        !state->owner->api.object_get_class ||
        !state->owner->api.class_get_method_from_name)
        return 0;
    items = snap_invoke(state->owner, state->listbox_list_items_method, listbox,
                        NULL, &ok);
    if (!ok || !items || !(items_class = state->owner->api.object_get_class(items)))
        return 0;
    count_method = state->owner->api.class_get_method_from_name(
        items_class, "get_Count", 0);
    item_method = state->owner->api.class_get_method_from_name(
        items_class, "get_Item", 1);
    if (!count_method || !item_method ||
        !snap_read_i32(state->owner, count_method, items, &count) ||
        count < 0 || (uint32_t)count > DFU_UI_SNAP_MAX_COMPONENTS)
        return 0;
    *index_out = -1;
    for (int32_t index = count - 1; index >= 0; --index) {
        void *parameters[1] = { &index };
        void *item;
        void *enabled_method;
        int enabled;

        item = snap_invoke(state->owner, item_method, items, parameters, &ok);
        if (!ok || !item ||
            !(enabled_method = snap_object_method(
                  state->owner, item, "get_Enabled", 0)) ||
            !snap_read_bool(state->owner, enabled_method, item, &enabled))
            return 0;
        if (enabled) {
            *index_out = index;
            break;
        }
    }
    return 1;
}

static void snap_standard_list_forget_window(dfu_ui_snap *state)
{
    int activation_a_owned;
    void *parent;

    if (!state)
        return;
    activation_a_owned = state->list_a_owned;
    parent = state->standard_list_parent;
    if (state->standard_list_window &&
        state->active_window == state->standard_list_window) {
        snap_exit_list_mode(state);
        snap_clear_selection(state);
        state->active_window = NULL;
        snap_stop_repeat(state);
    }
    state->standard_list_window = NULL;
    state->standard_listbox = NULL;
    state->standard_list_parent = NULL;
    state->standard_list_pointer_owned = 0;
    state->standard_list_needs_direction = 0;
    state->standard_list_probe_armed = 0;
    state->standard_list_blocked_mask = 0;
    if (activation_a_owned && parent)
        /* Any standard picker may close synchronously to its exact
         * PreviousWindow.  Fence the source A level at that boundary so a
         * picker selection cannot immediately activate the restored parent. */
        state->standard_list_blocked_mask |=
            1u << DFU_UI_SNAP_BUTTON_A;
}

static int snap_standard_list_probe_button(unsigned button)
{
    return button == DFU_UI_SNAP_BUTTON_A ||
           button == DFU_UI_SNAP_BUTTON_UP ||
           button == DFU_UI_SNAP_BUTTON_DOWN ||
           button == DFU_UI_SNAP_BUTTON_LEFT ||
           button == DFU_UI_SNAP_BUTTON_RIGHT;
}

static int snap_standard_list_resolve_class(dfu_ui_snap *state)
{
    static const char window_namespace[] =
        "DaggerfallWorkshop.Game.UserInterfaceWindows";
    dfu_osk *owner;

    if (!state || !state->owner)
        return 0;
    owner = state->owner;
    if (!owner->configured || !owner->managed_contract_ready ||
        !owner->image || !owner->api.class_from_name)
        return 0;
    if (!state->list_picker_window_class)
        state->list_picker_window_class = owner->api.class_from_name(
            owner->image, window_namespace, "DaggerfallListPickerWindow");
    return state->list_picker_window_class != NULL;
}

static int snap_standard_list_resolve_members(dfu_ui_snap *state)
{
    dfu_osk *owner;

    if (!snap_standard_list_resolve_class(state) || !state->owner)
        return 0;
    owner = state->owner;
    if (!owner->api.class_get_field_from_name)
        return 0;
    if (!state->list_picker_listbox_field)
        state->list_picker_listbox_field =
            owner->api.class_get_field_from_name(
                state->list_picker_window_class, "listBox");
    if (!state->list_picker_listbox_field)
        return 0;
    /* PreviousWindow is useful for the scoped parent fence, but it is not a
     * prerequisite for the common ListBox owner contract. */
    if (!state->popup_previous_window_method &&
        owner->api.class_get_method_from_name)
        state->popup_previous_window_method =
            owner->api.class_get_method_from_name(
                state->list_picker_window_class, "get_PreviousWindow", 0);
    return 1;
}

static int snap_standard_list_owner(const dfu_ui_snap *state, void *window)
{
    return state && window && state->list_picker_window_class &&
           state->owner && state->owner->api.object_get_class &&
           state->owner->api.object_get_class(window) ==
               state->list_picker_window_class;
}

static int snap_standard_list_walk_valid(const snap_walk *walk,
                                         void *listbox)
{
    return walk && listbox && !walk->overflow && !walk->listbox_invalid &&
           walk->listbox_count == 1u && walk->first_listbox == listbox;
}

static int snap_standard_list_window(
    dfu_ui_snap *state, dfu_osk_ui_pointer_contract *contract,
    void **window, void **panel, dfu_ui_snap_rect *usable, void **listbox)
{
    snap_walk walk;
    int active;
    void *candidate = NULL;

    if (!state || !contract || !window || !panel || !usable || !listbox ||
        !state->owner ||
        !state->owner->api.object_get_class ||
        !snap_get_navigation_contract(state, contract) ||
        !snap_active_window(state, contract, window, panel, usable, &active) ||
        !active || !*window)
        return 0;
    /* Resolve the optional owner class only after the normal active-window
     * contract is live.  Do not resolve the ListBox field until the exact
     * base picker is actually topmost. */
    if (!snap_standard_list_resolve_class(state) ||
        !snap_standard_list_owner(state, *window) ||
        !snap_standard_list_resolve_members(state) ||
        !state->owner->api.field_get_value)
        return 0;
    state->owner->api.field_get_value(*window, state->list_picker_listbox_field,
                                      &candidate);
    if (!candidate || !snap_listbox_contract_ready(state, candidate))
        return 0;
    memset(&walk, 0, sizeof(walk));
    snap_collect_panel(state, *panel, usable, 0, &walk);
    if (!snap_standard_list_walk_valid(&walk, candidate))
        return 0;
    *listbox = candidate;
    return 1;
}

static int snap_standard_list_selection_is_live(dfu_ui_snap *state,
                                                void *listbox)
{
    int32_t selected_index;
    uintptr_t identity;

    if (!state || !listbox || !state->list_mode ||
        !state->selected_is_list_row ||
        state->selected_listbox != listbox ||
        state->selected_identity == 0 ||
        !snap_read_i32(state->owner, state->listbox_selected_index_method,
                       listbox, &selected_index))
        return 0;

    if (selected_index == state->selected_list_index) {
        if (!snap_listbox_item_identity_at(state, listbox, selected_index,
                                           &identity) ||
            identity != state->selected_identity)
            return 0;
        return 1;
    }

    /* The owner changed SelectedIndex itself.  A window callback that rebuilds
     * the list does this in managed code - stepping back one dialogue level
     * through the list of topics is the concrete case - and the snap only sees
     * the result.  Adopt the owner's row instead of declaring the selection
     * dead: the next D-pad press must continue from the row the owner chose,
     * otherwise the first press after such a rebuild loses the selection. */
    {
        int enabled = 0;
        if (selected_index < 0 ||
            !snap_listbox_index_enabled(state, listbox, selected_index,
                                        &enabled) ||
            !enabled ||
            !snap_listbox_item_identity_at(state, listbox, selected_index,
                                           &identity))
            return 0;

        state->selected_list_index = selected_index;
        state->selected_identity = identity;
        return 1;
    }
}

static void snap_standard_list_observe_window(dfu_ui_snap *state)
{
    dfu_osk_ui_pointer_contract contract;
    dfu_ui_snap_rect usable;
    void *window = NULL;
    void *panel = NULL;
    void *listbox = NULL;
    int is_new;

    if (!state || !state->controller_mode || !state->owner ||
        dfu_osk_is_visible(state->owner)) {
        if (state && state->standard_list_window)
            snap_standard_list_forget_window(state);
        return;
    }
    if (!state->standard_list_window && !state->standard_list_probe_armed)
        return;
    /* A failed optional probe is a bounded no-op.  The input transaction or
     * the owner OnGUI boundary retires the arm after this observation.  Keep
     * it live during the transaction so a button callback that pushes a
     * picker can be observed by the following owner callback. */
    if (!snap_standard_list_window(state, &contract, &window, &panel, &usable,
                                   &listbox)) {
        if (state->standard_list_window)
            snap_standard_list_forget_window(state);
        return;
    }
    is_new = state->standard_list_window != window ||
             state->standard_listbox != listbox;
    if (is_new) {
        if (state->active_window != window ||
            state->standard_listbox != listbox) {
            snap_exit_list_mode(state);
            snap_clear_selection(state);
            state->active_window = window;
            snap_stop_repeat(state);
        }
        state->standard_list_window = window;
        state->standard_listbox = listbox;
        state->standard_list_parent = NULL;
        state->standard_list_needs_direction = 0;
        if (state->popup_previous_window_method) {
            int ok;

            state->standard_list_parent = snap_invoke(
                state->owner, state->popup_previous_window_method, window,
                NULL, &ok);
            if (!ok)
                state->standard_list_parent = NULL;
        }
        state->standard_list_pointer_owned = 0;
        if (state->input_down_mask & (1u << DFU_UI_SNAP_BUTTON_A))
            state->standard_list_blocked_mask |= 1u << DFU_UI_SNAP_BUTTON_A;
        for (int direction = DFU_UI_SNAP_UP;
             direction <= DFU_UI_SNAP_RIGHT; ++direction) {
            unsigned source_bit = snap_source_dpad_bit(
                (dfu_ui_snap_direction)direction);

            if (source_bit && (state->input_down_mask & source_bit)) {
                state->standard_list_blocked_mask |= source_bit;
                /* A release consumed by the fence never reaches
                 * snap_handle_button_once, which is the only other place that
                 * clears the owned bit.  Without this, the next physical
                 * press of the same direction would be ignored. */
                state->owned_dpad_mask &= ~(1u << (unsigned)direction);
                if (state->repeat_direction ==
                    (dfu_ui_snap_direction)direction)
                    snap_stop_repeat(state);
            }
        }
    }
    if (state->standard_list_pointer_owned)
        return;
    if (state->standard_list_needs_direction)
        return;
    if (!is_new && state->standard_list_window == window &&
        state->standard_listbox == listbox && state->list_mode &&
        state->selected_listbox == listbox) {
        int32_t selected_index;
        int selected_enabled = 0;

        /* A same-window rebuild that invalidates the owner index must not
         * retain a stale native row, and must not invent a direction during
         * an observation callback.  The next real UP/DOWN edge will choose
         * the last/first enabled item through the owner contract. */
        if (!snap_read_i32(state->owner, state->listbox_selected_index_method,
                           listbox, &selected_index) ||
            selected_index < 0 ||
            !snap_listbox_index_enabled(state, listbox, selected_index,
                                        &selected_enabled) ||
            !selected_enabled) {
            snap_exit_list_mode(state);
            snap_clear_selection(state);
            state->standard_list_needs_direction = 1;
            return;
        }
    }
    if (snap_standard_list_selection_is_live(state, listbox)) {
        /* Reapply only the pointer-only hover correction at the managed draw
         * boundary.  The owner SelectedIndex remains the logical selection. */
        (void)snap_clear_list_hover(state, listbox);
        return;
    }
    (void)snap_standard_list_establish_selection(
        state, window, panel, &contract, &usable, listbox);
}

/* A new controller-owned TopWindow inherits the old InputManager cursor
 * coordinates.  On the exact surfaces whose controls are consumed by native
 * ownership, those coordinates must not remain a visible/hovering pointer
 * until the controller actually moves.  This state is deliberately separate
 * from the qualified MessageBox logical edge fence and from ListBox
 * SelectedIndex ownership. */
static void snap_release_pointer_transition(dfu_ui_snap *state)
{
    if (!state || !state->pointer_transition_dormant)
        return;
    if (state->pointer_transition_input_manager &&
        state->pointer_transition_visible_saved_valid)
        (void)snap_write_cursor_visible(
            state, state->pointer_transition_input_manager,
            state->pointer_transition_visible_saved);
    state->pointer_transition_dormant = 0;
}

/* The hover latch never changes cursor visibility: it only arbitrates
 * BaseScreenComponent hover state while the owner already reports the cursor
 * hidden.  Retiring it must therefore leave the owner's value alone; the old
 * unconditional write of 1 could show the pointer in a cursor-free surface.
 * restore_visible != 0 is reserved for teardown, which must not leave a
 * snap-owned hide behind. */
static void snap_clear_pointer_hover_suppression(dfu_ui_snap *state,
                                                 int restore_visible)
{
    void *input_manager;

    if (!state)
        return;
    input_manager = state->pointer_hover_input_manager;
    if (restore_visible && input_manager)
        (void)snap_write_cursor_visible(state, input_manager, 1);
    state->pointer_hover_suppressed = 0;
    state->pointer_hover_window = NULL;
    state->pointer_hover_input_manager = NULL;
}

static void snap_forget_pointer_transition(dfu_ui_snap *state)
{
    if (!state)
        return;
    snap_release_pointer_transition(state);
    state->pointer_transition_window = NULL;
    state->pointer_transition_listbox = NULL;
    state->pointer_transition_input_manager = NULL;
    state->pointer_transition_visible_saved = 0;
    state->pointer_transition_visible_saved_valid = 0;
}

static void snap_observe_pointer_transition(dfu_ui_snap *state,
                                             void *input_manager)
{
    dfu_osk_ui_pointer_contract contract;
    dfu_ui_snap_rect usable;
    void *window = NULL;
    void *panel = NULL;
    void *listbox = NULL;
    void *owner_input_manager;
    void *klass;
    int active;
    int using_controller;
    int cursor_visible;
    int was_hover_suppressed;
    int ok;
    int target = 0;

    if (!state || !state->controller_mode || !state->owner ||
        dfu_osk_is_visible(state->owner) ||
        !state->owner->api.object_get_class ||
        !state->owner->input_manager_instance_method ||
        !state->owner->using_controller_method || !snap_resolve(state)) {
        snap_clear_pointer_hover_suppression(state, 0);
        snap_forget_pointer_transition(state);
        return;
    }

    owner_input_manager = snap_invoke(
        state->owner, state->owner->input_manager_instance_method, NULL,
        NULL, &ok);
    if (!ok || !owner_input_manager ||
        !snap_read_bool(state->owner, state->owner->using_controller_method,
                        owner_input_manager, &using_controller) ||
        !using_controller) {
        /* The owner left controller authority on its own.  Leave its cursor
         * visibility exactly as the owner set it for this frame. */
        snap_clear_pointer_hover_suppression(state, 0);
        snap_forget_pointer_transition(state);
        return;
    }
    /* The hook argument is expected to be the singleton above.  Use the
     * resolved object for the save/restore contract so a transient callback
     * argument cannot restore visibility into an unrelated object. */
    input_manager = owner_input_manager;
    if (!snap_get_navigation_contract(state, &contract) ||
        !snap_active_window(state, &contract, &window, &panel, &usable,
                            &active) ||
        !active || !window) {
        snap_forget_pointer_transition(state);
        return;
    }
    if (!snap_read_cursor_visible(state, input_manager, &cursor_visible)) {
        snap_clear_pointer_hover_suppression(state, 0);
        snap_forget_pointer_transition(state);
        return;
    }
    if (!cursor_visible) {
        was_hover_suppressed =
            state->pointer_hover_suppressed &&
            state->pointer_hover_window == window &&
            state->pointer_hover_input_manager == input_manager;
        state->pointer_hover_suppressed = 1;
        state->pointer_hover_window = window;
        state->pointer_hover_input_manager = input_manager;
        state->pointer_last_seen_x = contract.x;
        state->pointer_last_seen_y = contract.y;
        state->pointer_last_seen_valid = 1;
        /* This is the shared controller/pointer arbitration boundary.  The
         * native cursor is already hidden, but BaseScreenComponent.Update()
         * still treats the stored controller coordinates as MousePosition.
         * Clear every live component's hover/held-click state and every
         * ListBox pointer highlight without touching logical selection. */
        snap_clear_modal_pointer_state(state, panel, &usable);
        if (!was_hover_suppressed)
            snap_diag_marker(state, "POINTER_HOVER_SUPPRESSED", NULL);
        return;
    }
    if (state->pointer_hover_suppressed)
        snap_clear_pointer_hover_suppression(state, 0);

    klass = state->owner->api.object_get_class(window);
    if (klass && state->message_box_class &&
        klass == state->message_box_class) {
        target = 1;
    }
#if DFU_UI_SNAP_PHASE45_STANDARD_LIST_RUNTIME == 3
    else if (klass && state->list_picker_window_class) {
        dfu_osk_ui_pointer_contract list_contract;
        dfu_ui_snap_rect list_usable;
        void *list_window = NULL;
        void *list_panel = NULL;

        if (snap_standard_list_window(
                state, &list_contract, &list_window, &list_panel,
                &list_usable, &listbox) && list_window == window) {
            panel = list_panel;
            usable = list_usable;
            target = 1;
        } else {
            listbox = NULL;
        }
    }
#else
    (void)klass;
#endif
    if (!target) {
        snap_forget_pointer_transition(state);
        return;
    }

    if (state->pointer_transition_window == window &&
        state->pointer_transition_listbox == listbox &&
        state->pointer_transition_input_manager == input_manager) {
        if (state->pointer_transition_dormant) {
            (void)snap_write_cursor_visible(state, input_manager, 0);
            state->pointer_last_seen_x = contract.x;
            state->pointer_last_seen_y = contract.y;
            state->pointer_last_seen_valid = 1;
            snap_clear_modal_pointer_state(state, panel, &usable);
            if (listbox) {
                (void)snap_clear_component_pointer_state(state, listbox);
                (void)snap_clear_list_hover(state, listbox);
            }
        }
        return;
    }

    /* Keep a same-object cursor hidden across a child-to-child TopWindow
     * transition, but discard any old save when the InputManager object ever
     * changes.  The latter is fail-closed rather than carrying visibility
     * state across unrelated managed objects. */
    if (state->pointer_transition_window)
        snap_forget_pointer_transition(state);
    state->pointer_transition_window = window;
    state->pointer_transition_listbox = listbox;
    state->pointer_transition_input_manager = input_manager;
    state->pointer_last_seen_x = contract.x;
    state->pointer_last_seen_y = contract.y;
    state->pointer_last_seen_valid = 1;
    state->pointer_transition_visible_saved = 1;
    state->pointer_transition_visible_saved_valid =
        snap_read_cursor_visible(state, input_manager,
                                 &state->pointer_transition_visible_saved);
    state->pointer_transition_dormant = 1;
    (void)snap_write_cursor_visible(state, input_manager, 0);
    state->pointer_hover_suppressed = 1;
    state->pointer_hover_window = window;
    state->pointer_hover_input_manager = input_manager;
    snap_clear_modal_pointer_state(state, panel, &usable);
    if (listbox) {
        (void)snap_clear_component_pointer_state(state, listbox);
        (void)snap_clear_list_hover(state, listbox);
    }
    snap_diag_marker(state, "POINTER_TRANSITION_DORMANT_SET", NULL);
}

static int snap_standard_list_find_target(const snap_walk *walk, void *listbox,
                                          int32_t index, size_t *target_out)
{
    if (!walk || !listbox || !target_out)
        return 0;
    for (size_t target = 0; target < walk->target_count; ++target) {
        if (walk->metadata[target].is_list_row &&
            walk->metadata[target].listbox == listbox &&
            walk->metadata[target].list_index == index) {
            *target_out = target;
            return 1;
        }
    }
    return 0;
}

/* Establish the authentic controller-owned ListBox state as soon as a fresh
 * standard picker becomes topmost.  This deliberately does not write the
 * pointer position or cursor rectangle: list ownership hides the existing
 * controller cursor, while ListBox.SelectedIndex remains the sole activation
 * authority. */
static int snap_standard_list_establish_selection(
    dfu_ui_snap *state, void *window, void *panel,
    const dfu_osk_ui_pointer_contract *contract,
    const dfu_ui_snap_rect *usable, void *listbox)
{
    int32_t selected_index;
    int selected_enabled = 0;
    snap_walk walk;
    size_t target_index;

    if (!state || !window || !panel || !contract || !usable || !listbox ||
        !state->listbox_selected_index_method)
        return 0;
    if (!snap_read_i32(state->owner, state->listbox_selected_index_method,
                       listbox, &selected_index))
        return 0;
    if (selected_index < 0 ||
        !snap_listbox_index_enabled(state, listbox, selected_index,
                                    &selected_enabled) ||
        !selected_enabled) {
        /* Preserve the established picker entry behavior: a missing or
         * disabled owner index is rebased to the first enabled item.  The
         * directional path below still handles a later rebuild that leaves
         * SelectedIndex invalid, choosing first/last according to the real
         * DOWN/UP edge. */
        if (!snap_listbox_first_enabled_index(state, listbox,
                                              &selected_index) ||
            selected_index < 0) {
            snap_exit_list_mode(state);
            snap_clear_selection(state);
            (void)snap_clear_list_hover(state, listbox);
            return 1;
        }
    }
    if (!snap_reveal_list_selection(state, listbox, selected_index))
        return 0;
    memset(&walk, 0, sizeof(walk));
    snap_collect_panel(state, panel, usable, 0, &walk);
    if (!snap_standard_list_walk_valid(&walk, listbox) ||
        !snap_standard_list_find_target(&walk, listbox, selected_index,
                                        &target_index) ||
        !snap_select_list_target(state, &walk.metadata[target_index]) ||
        !snap_clear_list_hover(state, listbox))
        return 0;

    snap_clear_selection(state);
    state->active_window = window;
    state->selected_identity = walk.targets[target_index].identity;
    state->selected_listbox = listbox;
    state->selected_list_index = selected_index;
    state->selected_is_list_row = 1;
    state->standard_list_pointer_owned = 0;
    state->selected_cursor_x = state->live_cursor_x;
    state->selected_cursor_y = state->live_cursor_y;
    snap_enter_list_mode(state);
    /* The hover clear above is a precondition of this ownership claim; a
     * failure there returns before any of this state is written.  Reporting a
     * failure now, after list mode is entered, would leave the row selected and
     * the stale hover in place, which is the two-highlight state. */
    return 1;
}

static int snap_standard_list_commit_selection(
    dfu_ui_snap *state, void *window, void *listbox, int32_t index,
    snap_walk *walk, const dfu_osk_ui_pointer_contract *contract,
    const dfu_ui_snap_rect *usable)
{
    size_t target_index;
    const snap_target_metadata *metadata;

    if (!state || !window || !listbox || !walk || !contract || !usable ||
        !snap_standard_list_find_target(walk, listbox, index, &target_index))
        return 0;
    metadata = &walk->metadata[target_index];
    if (!snap_select_list_target(state, metadata) ||
        !snap_write_cursor(state, contract, &walk->targets[target_index].rect,
                           1) ||
        !snap_clear_list_hover(state, listbox))
        return 0;
    snap_exit_list_mode(state);
    snap_clear_selection(state);
    state->active_window = window;
    state->selected_identity = walk->targets[target_index].identity;
    state->selected_listbox = listbox;
    state->selected_list_index = index;
    state->selected_is_list_row = 1;
    state->standard_list_pointer_owned = 0;
    state->selected_cursor_x = state->live_cursor_x;
    state->selected_cursor_y = state->live_cursor_y;
    snap_enter_list_mode(state);
    return 1;
}

static int snap_standard_list_prepare_selection(
    dfu_ui_snap *state, void *window, void *panel,
    const dfu_osk_ui_pointer_contract *contract,
    const dfu_ui_snap_rect *usable, dfu_ui_snap_direction direction,
    snap_walk *walk, int *edge_consumed)
{
    int32_t selected_index;
    int32_t target_index;
    size_t target_walk_index;
    int selected_enabled = 0;
    int invalid_origin;
    int ok;

    if (edge_consumed)
        *edge_consumed = 0;
    if (!state || !window || !panel || !contract || !usable || !walk ||
        !edge_consumed || !state->standard_listbox ||
        (direction != DFU_UI_SNAP_UP && direction != DFU_UI_SNAP_DOWN) ||
        !snap_read_i32(state->owner, state->listbox_selected_index_method,
                       state->standard_listbox, &selected_index))
        return 0;
    invalid_origin = selected_index < 0 ||
                     !snap_listbox_index_enabled(state, state->standard_listbox,
                                                 selected_index,
                                                 &selected_enabled) ||
                     !selected_enabled;
    target_index = selected_index;
    if (invalid_origin) {
        if (direction == DFU_UI_SNAP_DOWN)
            ok = snap_listbox_first_enabled_index(state, state->standard_listbox,
                                                  &target_index);
        else
            ok = snap_listbox_last_enabled_index(state, state->standard_listbox,
                                                 &target_index);
        if (!ok || target_index < 0) {
            *edge_consumed = 1;
            state->active_window = window;
            snap_clear_selection(state);
            return 1;
        }
    }
    if (!snap_reveal_list_selection(state, state->standard_listbox,
                                     target_index)) {
        *edge_consumed = 1;
        return 1;
    }
    memset(walk, 0, sizeof(*walk));
    snap_collect_panel(state, panel, usable, 0, walk);
    if (!snap_standard_list_walk_valid(walk, state->standard_listbox) ||
        !snap_standard_list_find_target(
            walk, state->standard_listbox, target_index,
            &target_walk_index)) {
        /* Rebuilding the owner list can make the first collection stale.
         * Leave the edge consumed rather than choosing from an unrelated
         * stale cursor target. */
        *edge_consumed = 1;
        return 1;
    }
    if (state->selected_identity !=
            walk->targets[target_walk_index].identity ||
        state->selected_listbox != state->standard_listbox ||
        state->selected_list_index != target_index ||
        !state->selected_is_list_row || state->standard_list_pointer_owned) {
        if (!snap_standard_list_commit_selection(
                state, window, state->standard_listbox, target_index, walk,
                contract, usable))
            return 0;
    }
    /* An invalid owner SelectedIndex is rebased to the edge item.  The first
     * D-pad edge selects that item; a second edge is required to move again. */
    *edge_consumed = invalid_origin;
    return 1;
}

/* Candidates B/C are deliberately input-edge transactions, not observers.
 * The path may already have cached the exact picker class/field for
 * FOOD, but this function is the only production entry that admits the
 * generic owner. It is called only after the caller has a fresh
 * physical D-pad/A edge and has already established the normal active-window
 * contract. */
static void snap_standard_list_b_marker(dfu_ui_snap *state,
                                        dfu_ui_snap_direction direction,
                                        const char *event,
                                        const char *result)
    DFU_UI_SNAP_MAYBE_UNUSED;

static void snap_standard_list_b_marker(dfu_ui_snap *state,
                                        dfu_ui_snap_direction direction,
                                        const char *event,
                                        const char *result)
{
    snap_diag(state, event, direction, 0u, result);
}

static int snap_standard_list_b_admit(
    dfu_ui_snap *state, dfu_ui_snap_direction direction, void *window,
    void *panel, const dfu_osk_ui_pointer_contract *contract,
    const dfu_ui_snap_rect *usable, int for_activation)
{
    snap_walk walk;
    void *candidate = NULL;
    int is_new;

    snap_standard_list_b_marker(state, direction, "STANDARD_LIST_B_ENTRY",
                                "begin");
    if (!state || !state->owner || !window || !panel || !contract || !usable ||
        !state->owner->api.object_get_class ||
        !state->list_picker_window_class ||
        state->owner->api.object_get_class(window) == NULL) {
        snap_standard_list_b_marker(state, direction, "TOP_WINDOW_OK", "fail");
        return SNAP_STANDARD_LIST_B_NOT_PICKER;
    }
    snap_standard_list_b_marker(state, direction, "TOP_WINDOW_OK", "ok");
    if (state->owner->api.object_get_class(window) !=
        state->list_picker_window_class) {
        if (state->standard_list_probe_armed)
            snap_standard_list_forget_window(state);
        snap_standard_list_b_marker(state, direction, "EXACT_PICKER_OK",
                                    "fail");
        return SNAP_STANDARD_LIST_B_NOT_PICKER;
    }
    snap_standard_list_b_marker(state, direction, "EXACT_PICKER_OK", "ok");

    snap_standard_list_b_marker(state, direction, "LIST_FIELD_RESOLVE_BEGIN",
                                "begin");
    if (!state->list_picker_listbox_field) {
        if (!state->owner->api.class_get_field_from_name)
            state->list_picker_listbox_field = NULL;
        else
            state->list_picker_listbox_field =
                state->owner->api.class_get_field_from_name(
                    state->list_picker_window_class, "listBox");
    }
    if (!state->list_picker_listbox_field ||
        !state->owner->api.field_get_value) {
        snap_standard_list_b_marker(state, direction,
                                    "LIST_FIELD_RESOLVE_FAIL", "fail");
        snap_standard_list_forget_window(state);
        return SNAP_STANDARD_LIST_B_FAIL_CLOSED;
    }
    snap_standard_list_b_marker(state, direction, "LIST_FIELD_RESOLVE_OK",
                                "ok");

    snap_standard_list_b_marker(state, direction, "CONTRACT_RESOLVE_BEGIN",
                                "begin");
    if (!state->popup_previous_window_method &&
        state->owner->api.class_get_method_from_name)
        state->popup_previous_window_method =
            state->owner->api.class_get_method_from_name(
                state->list_picker_window_class, "get_PreviousWindow", 0);
    state->owner->api.field_get_value(window,
                                      state->list_picker_listbox_field,
                                      &candidate);
    if (!candidate || !snap_listbox_contract_ready(state, candidate)) {
        snap_standard_list_b_marker(state, direction,
                                    "CONTRACT_RESOLVE_FAIL", "fail");
        snap_standard_list_forget_window(state);
        return SNAP_STANDARD_LIST_B_FAIL_CLOSED;
    }
    snap_standard_list_b_marker(state, direction, "CONTRACT_RESOLVE_OK", "ok");

    snap_standard_list_b_marker(state, direction, "TREE_VALIDATE_BEGIN",
                                "begin");
    memset(&walk, 0, sizeof(walk));
    snap_collect_panel(state, panel, usable, 0, &walk);
    if (!snap_standard_list_walk_valid(&walk, candidate)) {
        snap_standard_list_b_marker(state, direction, "TREE_VALIDATE_FAIL",
                                    "fail");
        snap_standard_list_forget_window(state);
        return SNAP_STANDARD_LIST_B_FAIL_CLOSED;
    }
    snap_standard_list_b_marker(state, direction, "TREE_VALIDATE_OK", "ok");

    /* The owner SelectedIndex is the logical authority.  highlightedIndex is
     * only pointer hover, so clear a stale pointer highlight at the explicit
     * admission edge before any owner navigation can become visible.  This
     * remains fail-closed and does not add a passive frame/OnGUI reflection
     * path. */
    if (!snap_clear_list_hover(state, candidate)) {
        snap_standard_list_b_marker(state, direction, "TREE_VALIDATE_FAIL",
                                    "hover-clear");
        snap_standard_list_forget_window(state);
        return SNAP_STANDARD_LIST_B_FAIL_CLOSED;
    }

    is_new = state->standard_list_window != window ||
             state->standard_listbox != candidate ||
             !state->standard_list_probe_armed;
    if (is_new) {
        if (state->active_window != window ||
            state->standard_listbox != candidate) {
            snap_exit_list_mode(state);
            snap_clear_selection(state);
            state->active_window = window;
            snap_stop_repeat(state);
        }
        state->standard_list_window = window;
        state->standard_listbox = candidate;
        state->standard_list_parent = NULL;
        if (state->popup_previous_window_method) {
            int ok;

            state->standard_list_parent = snap_invoke(
                state->owner, state->popup_previous_window_method, window,
                NULL, &ok);
            if (!ok)
                state->standard_list_parent = NULL;
        }
        state->standard_list_pointer_owned = 0;
    }
    /* In Candidates B/C this existing probe bit is an explicit-admission bit;
     * it is never armed by polling, cursor movement, or owner OnGUI. */
    state->standard_list_probe_armed = 1;

    if (for_activation && !state->list_mode) {
        snap_standard_list_b_marker(state, direction, "NAVIGATION_BEGIN",
                                    "begin");
        if (!snap_standard_list_establish_selection(
                state, window, panel, contract, usable, candidate)) {
            snap_standard_list_b_marker(state, direction, "NAVIGATION_FAIL",
                                        "fail");
            snap_standard_list_forget_window(state);
            return SNAP_STANDARD_LIST_B_FAIL_CLOSED;
        }
        snap_standard_list_b_marker(state, direction, "NAVIGATION_OK", "ok");
    }
    return SNAP_STANDARD_LIST_B_ADMITTED;
}

/* Candidate C uses the project-wide generic repeat clock for an already
 * admitted standard picker.  This is a state-only fence: repeat validation
 * never resolves managed classes, fields, or the live component tree from a
 * frame tick. */
static int snap_standard_list_repeat_owner_active(
    const dfu_ui_snap *state)
    DFU_UI_SNAP_MAYBE_UNUSED;

static int snap_standard_list_repeat_owner_active(
    const dfu_ui_snap *state)
{
    return state && state->standard_list_probe_armed &&
           state->standard_list_window && state->standard_listbox &&
           state->active_window == state->standard_list_window &&
           state->list_mode && state->selected_is_list_row &&
           state->selected_listbox == state->standard_listbox &&
           state->selected_identity != 0;
}

/* Candidate A keeps the standard-list implementation above in the
 * translation unit, but production dispatch uses this exact FOOD
 * contract when DFU_UI_SNAP_PHASE45_STANDARD_LIST_RUNTIME is zero. The
 * current standard_* fields are storage-compatible with the former food_*
 * fields; none of the global exact-base admission or probe logic is used. */
static void snap_phase44_food_list_forget_window(dfu_ui_snap *state)
{
    int activation_a_owned;

    if (!state)
        return;
    activation_a_owned = state->list_a_owned;
    if (state->standard_list_window &&
        state->active_window == state->standard_list_window) {
        snap_exit_list_mode(state);
        snap_clear_selection(state);
        state->active_window = NULL;
        snap_stop_repeat(state);
    }
    state->standard_list_window = NULL;
    state->standard_listbox = NULL;
    state->standard_list_pointer_owned = 0;
    state->standard_list_probe_armed = 0;
    state->standard_list_blocked_mask = 0;
    if (activation_a_owned && state->npc_choice_window)
        /* Preserve the parent choice fence for synchronous FOOD
         * picker return. */
        state->npc_choice_blocked_mask |= 1u << DFU_UI_SNAP_BUTTON_A;
}

static int snap_phase44_food_list_window(
    dfu_ui_snap *state, dfu_osk_ui_pointer_contract *contract,
    void **window, void **panel, dfu_ui_snap_rect *usable, void **listbox)
{
    int active;
    void *previous = NULL;
    void *candidate = NULL;

    if (!state || !contract || !window || !panel || !usable || !listbox ||
        !state->list_picker_window_class || !state->list_picker_listbox_field ||
        !state->popup_previous_window_method || !state->owner ||
        !state->owner->api.object_get_class ||
        !snap_get_navigation_contract(state, contract) ||
        !snap_active_window(state, contract, window, panel, usable, &active) ||
        !active || !*window ||
        state->owner->api.object_get_class(*window) !=
            state->list_picker_window_class)
        return 0;
    previous = snap_invoke(state->owner, state->popup_previous_window_method,
                           *window, NULL, &active);
    if (!active || !previous || !state->tavern_window_class ||
        state->owner->api.object_get_class(previous) !=
            state->tavern_window_class)
        return 0;
    state->owner->api.field_get_value(*window, state->list_picker_listbox_field,
                                      &candidate);
    if (!candidate || !snap_component_is_listbox(state, candidate))
        return 0;
    *listbox = candidate;
    return 1;
}

static void snap_phase44_food_list_observe_window(dfu_ui_snap *state)
{
    dfu_osk_ui_pointer_contract contract;
    dfu_ui_snap_rect usable;
    void *window = NULL;
    void *panel = NULL;
    void *listbox = NULL;
    int is_new;

    if (!state || !state->controller_mode || !state->owner ||
        dfu_osk_is_visible(state->owner) ||
        !snap_phase44_food_list_window(state, &contract, &window, &panel,
                                       &usable, &listbox)) {
        if (state && state->standard_list_window &&
            (!state->standard_list_probe_armed ||
             state->active_window != state->standard_list_window))
            snap_phase44_food_list_forget_window(state);
        return;
    }
    /* A Candidate B admission owns this exact window. Passive 
     * observation must not re-establish or otherwise process the same edge.
     * If the owner changed, drop the old admission before considering a new
     * FOOD picker. */
    if (state->standard_list_probe_armed &&
        (state->standard_list_window != window ||
         state->standard_listbox != listbox)) {
        snap_standard_list_forget_window(state);
    }
    if (state->standard_list_probe_armed)
        return;
    is_new = state->standard_list_window != window ||
             state->standard_listbox != listbox;
    if (is_new) {
        if (state->active_window != window ||
            state->standard_listbox != listbox) {
            snap_exit_list_mode(state);
            snap_clear_selection(state);
            state->active_window = window;
            snap_stop_repeat(state);
        }
        state->standard_list_window = window;
        state->standard_listbox = listbox;
        state->standard_list_pointer_owned = 0;
        if (state->input_down_mask & (1u << DFU_UI_SNAP_BUTTON_A))
            state->standard_list_blocked_mask |= 1u << DFU_UI_SNAP_BUTTON_A;
        for (int direction = DFU_UI_SNAP_UP;
             direction <= DFU_UI_SNAP_RIGHT; ++direction) {
            unsigned source_bit = snap_source_dpad_bit(
                (dfu_ui_snap_direction)direction);

            if (source_bit && (state->input_down_mask & source_bit)) {
                state->standard_list_blocked_mask |= source_bit;
                /* A release consumed by the fence never reaches
                 * snap_handle_button_once, which is the only other place that
                 * clears the owned bit.  Without this, the next physical
                 * press of the same direction would be ignored. */
                state->owned_dpad_mask &= ~(1u << (unsigned)direction);
                if (state->repeat_direction ==
                    (dfu_ui_snap_direction)direction)
                    snap_stop_repeat(state);
            }
        }
    }
    if (!state->standard_list_pointer_owned &&
        (!state->list_mode || !state->selected_is_list_row ||
         state->selected_listbox != listbox))
        (void)snap_phase44_food_list_establish_selection(
            state, window, panel, &contract, &usable, listbox);
}

static int snap_phase44_food_list_find_target(const snap_walk *walk,
                                              void *listbox, int32_t index,
                                              size_t *target_out)
{
    if (!walk || !listbox || !target_out)
        return 0;
    for (size_t target = 0; target < walk->target_count; ++target) {
        if (walk->metadata[target].is_list_row &&
            walk->metadata[target].listbox == listbox &&
            walk->metadata[target].list_index == index) {
            *target_out = target;
            return 1;
        }
    }
    return 0;
}

static int snap_phase44_food_list_establish_selection(
    dfu_ui_snap *state, void *window, void *panel,
    const dfu_osk_ui_pointer_contract *contract,
    const dfu_ui_snap_rect *usable, void *listbox)
{
    int32_t selected_index;
    int selected_enabled = 0;
    snap_walk walk;
    size_t target_index;

    if (!state || !window || !panel || !contract || !usable || !listbox ||
        !state->listbox_selected_index_method)
        return 0;
    if (!snap_read_i32(state->owner, state->listbox_selected_index_method,
                       listbox, &selected_index))
        return 0;
    if (selected_index < 0 ||
        !snap_listbox_index_enabled(state, listbox, selected_index,
                                    &selected_enabled) ||
        !selected_enabled) {
        if (!snap_listbox_first_enabled_index(state, listbox,
                                              &selected_index) ||
            selected_index < 0)
            return 0;
    }
    if (!snap_reveal_list_selection(state, listbox, selected_index))
        return 0;
    memset(&walk, 0, sizeof(walk));
    snap_collect_panel(state, panel, usable, 0, &walk);
    if (walk.overflow ||
        !snap_phase44_food_list_find_target(&walk, listbox, selected_index,
                                            &target_index) ||
        !snap_select_list_target(state, &walk.metadata[target_index]) ||
        !snap_clear_list_hover(state, listbox))
        return 0;

    snap_clear_selection(state);
    state->active_window = window;
    state->selected_identity = walk.targets[target_index].identity;
    state->selected_listbox = listbox;
    state->selected_list_index = selected_index;
    state->selected_is_list_row = 1;
    state->standard_list_pointer_owned = 0;
    state->selected_cursor_x = state->live_cursor_x;
    state->selected_cursor_y = state->live_cursor_y;
    snap_enter_list_mode(state);
    /* The hover clear above is a precondition of this ownership claim; a
     * failure there returns before any of this state is written.  Reporting a
     * failure now, after list mode is entered, would leave the row selected and
     * the stale hover in place, which is the two-highlight state. */
    return 1;
}

static int snap_phase44_food_list_commit_selection(
    dfu_ui_snap *state, void *window, void *listbox, int32_t index,
    snap_walk *walk, const dfu_osk_ui_pointer_contract *contract,
    const dfu_ui_snap_rect *usable)
{
    size_t target_index;
    const snap_target_metadata *metadata;

    if (!state || !window || !listbox || !walk || !contract || !usable ||
        !snap_phase44_food_list_find_target(walk, listbox, index,
                                            &target_index))
        return 0;
    metadata = &walk->metadata[target_index];
    if (!snap_select_list_target(state, metadata) ||
        !snap_write_cursor(state, contract, &walk->targets[target_index].rect,
                           1) ||
        !snap_clear_list_hover(state, listbox))
        return 0;
    snap_exit_list_mode(state);
    snap_clear_selection(state);
    state->active_window = window;
    state->selected_identity = walk->targets[target_index].identity;
    state->selected_listbox = listbox;
    state->selected_list_index = index;
    state->selected_is_list_row = 1;
    state->standard_list_pointer_owned = 0;
    state->selected_cursor_x = state->live_cursor_x;
    state->selected_cursor_y = state->live_cursor_y;
    snap_enter_list_mode(state);
    return 1;
}

static int snap_phase44_food_list_prepare_selection(
    dfu_ui_snap *state, void *window, void *panel,
    const dfu_osk_ui_pointer_contract *contract,
    const dfu_ui_snap_rect *usable, dfu_ui_snap_direction direction,
    snap_walk *walk, int *edge_consumed)
{
    int32_t selected_index;
    int32_t target_index;
    size_t target_walk_index;
    int selected_enabled = 0;
    int invalid_origin;
    int ok;

    if (edge_consumed)
        *edge_consumed = 0;
    if (!state || !window || !panel || !contract || !usable || !walk ||
        !edge_consumed || !state->standard_listbox ||
        (direction != DFU_UI_SNAP_UP && direction != DFU_UI_SNAP_DOWN) ||
        !snap_read_i32(state->owner, state->listbox_selected_index_method,
                       state->standard_listbox, &selected_index))
        return 0;
    invalid_origin = selected_index < 0 ||
                     !snap_listbox_index_enabled(state,
                                                 state->standard_listbox,
                                                 selected_index,
                                                 &selected_enabled) ||
                     !selected_enabled;
    target_index = selected_index;
    if (invalid_origin) {
        if (direction == DFU_UI_SNAP_DOWN)
            ok = snap_listbox_first_enabled_index(state,
                                                  state->standard_listbox,
                                                  &target_index);
        else
            ok = snap_listbox_last_enabled_index(state,
                                                 state->standard_listbox,
                                                 &target_index);
        if (!ok || target_index < 0) {
            *edge_consumed = 1;
            state->active_window = window;
            snap_clear_selection(state);
            return 1;
        }
    }
    if (!snap_reveal_list_selection(state, state->standard_listbox,
                                    target_index)) {
        *edge_consumed = 1;
        return 1;
    }
    memset(walk, 0, sizeof(*walk));
    snap_collect_panel(state, panel, usable, 0, walk);
    if (walk->overflow ||
        !snap_phase44_food_list_find_target(walk, state->standard_listbox,
                                            target_index,
                                            &target_walk_index)) {
        /* Preserve the consumed-edge behavior across a rebuild. */
        *edge_consumed = 1;
        return 1;
    }
    if (state->selected_identity !=
            walk->targets[target_walk_index].identity ||
        state->selected_listbox != state->standard_listbox ||
        state->selected_list_index != target_index ||
        !state->selected_is_list_row || state->standard_list_pointer_owned) {
        if (!snap_phase44_food_list_commit_selection(
                state, window, state->standard_listbox, target_index, walk,
                contract, usable))
            return 0;
    }
    *edge_consumed = invalid_origin;
    return 1;
}

static int snap_class_select_window(
    dfu_ui_snap *state, dfu_osk_ui_pointer_contract *contract,
    void **window, void **panel, dfu_ui_snap_rect *usable)
{
    int active;

    if (!state || !contract || !window || !panel || !usable ||
        !state->class_select_window_class || !state->owner ||
        !state->owner->api.object_get_class ||
        !snap_get_ui_pointer_contract(state, contract) ||
        !snap_active_window(state, contract, window, panel, usable, &active) ||
        !active || !*window)
        return 0;
    return state->owner->api.object_get_class(*window) ==
           state->class_select_window_class;
}

static void *snap_class_listbox_from_walk(const snap_walk *walk)
{
    void *listbox = NULL;

    if (!walk)
        return NULL;
    for (size_t index = 0; index < walk->target_count; ++index) {
        if (!walk->metadata[index].is_list_row)
            continue;
        if (listbox && listbox != walk->metadata[index].listbox)
            return NULL;
        listbox = walk->metadata[index].listbox;
    }
    return listbox;
}

static int snap_reveal_list_selection(dfu_ui_snap *state, void *listbox,
                                      int32_t selected_index)
{
    int32_t vertical_mode;
    int32_t scroll_index;
    int32_t rows_displayed;

    if (!state || !listbox || selected_index < 0 ||
        !snap_read_i32_field(state->owner, listbox,
                             state->listbox_vertical_scroll_mode_field,
                             &vertical_mode) ||
        !snap_read_i32(state->owner, state->listbox_scroll_index_method,
                       listbox, &scroll_index))
        return 0;
    if (vertical_mode == 1)
        return snap_keep_list_selection_visible(state, listbox,
                                                selected_index);
    if (vertical_mode != 0 ||
        !snap_read_i32(state->owner, state->listbox_rows_displayed_method,
                       listbox, &rows_displayed) ||
        scroll_index < 0 || rows_displayed <= 0)
        return 0;

    while (selected_index < scroll_index) {
        int32_t next_scroll;
        int ok;

        if (!state->listbox_scroll_up_method)
            return 0;
        for (unsigned step = 0;
             step < DFU_UI_SNAP_CONVERSATION_MAX_SCROLL_STEPS; ++step) {
            (void)snap_invoke(state->owner, state->listbox_scroll_up_method,
                              listbox, NULL, &ok);
            if (!ok ||
                !snap_read_i32(state->owner,
                               state->listbox_scroll_index_method, listbox,
                               &next_scroll) ||
                next_scroll < 0 || next_scroll >= scroll_index)
                return 0;
            scroll_index = next_scroll;
            if (selected_index >= scroll_index)
                break;
        }
        if (selected_index < scroll_index)
            return 0;
    }
    while (selected_index >= scroll_index &&
           selected_index - scroll_index >= rows_displayed) {
        int32_t next_scroll;
        int ok;

        if (!state->listbox_scroll_down_method)
            return 0;
        for (unsigned step = 0;
             step < DFU_UI_SNAP_CONVERSATION_MAX_SCROLL_STEPS; ++step) {
            (void)snap_invoke(state->owner, state->listbox_scroll_down_method,
                              listbox, NULL, &ok);
            if (!ok ||
                !snap_read_i32(state->owner,
                               state->listbox_scroll_index_method, listbox,
                               &next_scroll) ||
                next_scroll <= scroll_index)
                return 0;
            scroll_index = next_scroll;
            if (selected_index < scroll_index ||
                selected_index - scroll_index < rows_displayed)
                break;
        }
        if (selected_index < scroll_index ||
            selected_index - scroll_index >= rows_displayed)
            return 0;
    }
    return selected_index >= scroll_index &&
           selected_index - scroll_index < rows_displayed;
}

static int snap_commit_class_selection(dfu_ui_snap *state, void *window,
                                       void *listbox, int32_t selected_index,
                                       uintptr_t selected_identity)
{
    if (!state || !window || !listbox || selected_index < 0 ||
        selected_identity == 0 || !state->class_select_window_class ||
        !state->owner || !state->owner->api.object_get_class ||
        state->owner->api.object_get_class(window) !=
            state->class_select_window_class ||
        !snap_clear_list_hover(state, listbox))
        return 0;

    state->active_window = window;
    state->class_window = window;
    state->class_pointer_owned = 0;
    state->selected_identity = selected_identity;
    state->selected_listbox = listbox;
    state->selected_list_index = selected_index;
    state->selected_is_list_row = 1;
    snap_enter_list_mode(state);
    return 1;
}

static int snap_synchronize_class_selection(
    dfu_ui_snap *state, void *window, void *panel,
    const dfu_ui_snap_rect *usable, snap_walk *walk)
{
    void *class_listbox;
    int32_t owner_selected_index;
    int32_t selected_index;
    int ok;
    size_t selected_target = 0;
    int target_found = 0;
    int preserve_semantic_mode;

    if (!state || !window || !panel || !usable || !walk ||
        !state->class_select_window_class ||
        !state->owner->api.object_get_class ||
        state->owner->api.object_get_class(window) !=
            state->class_select_window_class)
        return 0;
    class_listbox = snap_class_listbox_from_walk(walk);
    if (!class_listbox ||
        !state->listbox_selected_index_method ||
        !state->listbox_select_index_method)
        return 0;
    if (!snap_read_i32(state->owner, state->listbox_selected_index_method,
                       class_listbox, &owner_selected_index) ||
        !snap_listbox_first_enabled_index(state, class_listbox,
                                          &selected_index) ||
        selected_index < 0)
        return 0;
    if (owner_selected_index != selected_index) {
        void *parameters[1];

        parameters[0] = &selected_index;
        (void)snap_invoke(state->owner, state->listbox_select_index_method,
                          class_listbox, parameters, &ok);
        if (!ok ||
            !snap_read_i32(state->owner, state->listbox_selected_index_method,
                           class_listbox, &owner_selected_index) ||
            owner_selected_index != selected_index)
            return 0;
    }
    if (!snap_reveal_list_selection(state, class_listbox, selected_index))
        return 0;

    preserve_semantic_mode =
        snap_class_semantic_selection_active(state) &&
        state->class_window == window &&
        state->selected_listbox == class_listbox;
    if (!preserve_semantic_mode) {
        snap_exit_list_mode(state);
        snap_clear_selection(state);
    }
    memset(walk, 0, sizeof(*walk));
    snap_collect_panel(state, panel, usable, 0, walk);
    for (size_t index = 0; index < walk->target_count; ++index) {
        if (walk->metadata[index].is_list_row &&
            walk->metadata[index].listbox == class_listbox &&
            walk->metadata[index].list_index == selected_index) {
            selected_target = index;
            target_found = 1;
            break;
        }
    }
    if (!target_found)
        return 0;
    return snap_commit_class_selection(
        state, window, class_listbox, selected_index,
        walk->targets[selected_target].identity);
}

static void snap_class_observe_window(dfu_ui_snap *state)
{    dfu_osk_ui_pointer_contract contract;
    dfu_ui_snap_rect usable;
    snap_walk walk;
    void *window = NULL;
    void *panel = NULL;
    void *class_listbox;
    uintptr_t selected_identity;
    int32_t selected_index;
    int active;
    int class_entry;

    if (!state || !state->controller_mode || !state->owner ||
        dfu_osk_is_visible(state->owner) || !snap_resolve(state) ||
        !state->class_select_window_class ||
        !state->owner->api.object_get_class ||
        !snap_get_ui_pointer_contract(state, &contract) ||
        !snap_active_window(state, &contract, &window, &panel, &usable,
                            &active) ||
        !active || !window)
        return;
    if (state->owner->api.object_get_class(window) !=
        state->class_select_window_class) {
        if (state->class_window) {
            if (state->active_window == state->class_window) {
                snap_exit_list_mode(state);
                snap_clear_selection(state);
                state->active_window = NULL;
                snap_stop_repeat(state);
            }
            state->class_window = NULL;
            state->class_pointer_owned = 0;
            state->class_a_armed = 0;
        }
        return;
    }
    class_entry = state->class_window != window;
    if (class_entry) {
        state->class_window = window;
        state->class_pointer_owned = 0;
        state->class_a_armed = 0;
        snap_stop_repeat(state);
        if (state->active_window != window) {
            state->active_window = window;
            snap_exit_list_mode(state);
            snap_clear_selection(state);
        }
    }
    if (state->class_pointer_owned)
        return;
    memset(&walk, 0, sizeof(walk));
    snap_collect_panel(state, panel, &usable, 0, &walk);
    class_listbox = snap_class_listbox_from_walk(&walk);
    if (!class_listbox)
        return;
    if (state->list_mode && state->selected_is_list_row &&
        state->selected_listbox == class_listbox &&
        snap_read_i32(state->owner, state->listbox_selected_index_method,
                      class_listbox, &selected_index) &&
        selected_index == state->selected_list_index &&
        snap_listbox_item_identity_at(state, class_listbox, selected_index,
                                      &selected_identity) &&
        selected_identity == state->selected_identity) {
        (void)snap_clear_list_hover(state, class_listbox);
        return;
    }
    if (!snap_synchronize_class_selection(state, window, panel, &usable,
                                          &walk)) {
        snap_exit_list_mode(state);
        snap_clear_selection(state);
        /* Keep an unreflectable first frame retryable.  Do not latch an empty
         * exact-owner selection that would let A fall through to pointer
         * activation on later frames. */
        if (class_entry) {
            state->class_window = NULL;
            state->class_pointer_owned = 0;
            state->class_a_armed = 0;
        }
    }
}

static void snap_class_note_cursor_moved(dfu_ui_snap *state)
{
    dfu_osk_ui_pointer_contract contract;
    dfu_ui_snap_rect usable;
    void *window = NULL;
    void *panel = NULL;

    if (!state || !state->controller_mode || !state->owner ||
        dfu_osk_is_visible(state->owner) ||
        !snap_class_select_window(state, &contract, &window, &panel,
                                  &usable))
        return;
    if (state->class_window != window) {
        state->class_window = window;
        state->class_a_armed = 0;
        snap_stop_repeat(state);
        if (state->active_window != window) {
            state->active_window = window;
            snap_exit_list_mode(state);
            snap_clear_selection(state);
        }
    }
    state->class_pointer_owned = 1;
}

static int snap_synchronize_conversation_topic_selection(
    dfu_ui_snap *state, void *window, void *panel,
    const dfu_osk_ui_pointer_contract *contract,
    const dfu_ui_snap_rect *usable, snap_walk *walk)
{
    void *topic_listbox;
    int32_t first_index;
    int32_t selected_index;
    int32_t owner_index;
    int owner_enabled = 0;
    int adopt_owner = 0;
    int ok = 0;
    size_t selected_target = 0;
    int target_found = 0;

    if (!state || !window || !panel || !contract || !usable || !walk)
        return 0;
    topic_listbox = snap_find_conversation_topic_listbox(state, panel);
    if (!topic_listbox ||
        !state->listbox_selected_index_method ||
        !state->listbox_select_index_method)
        return 0;
    if (!snap_read_i32(state->owner, state->listbox_selected_index_method,
                       topic_listbox, &owner_index) ||
        owner_index < 0 ||
        !snap_listbox_index_enabled(state, topic_listbox, owner_index,
                                    &owner_enabled) ||
        !owner_enabled)
        adopt_owner = 0;
    else
        adopt_owner = 1;

    /* The owner list has just been rebuilt (a dialogue level was left or
     * entered).  ListBox.SelectedIndex is the logical authority there: when it
     * still points at an enabled row, adopt it and keep the owner's scroll
     * position.  Only an invalid owner index is rebased to the first enabled
     * row, and only that case scrolls the list to the top - forcing the first
     * row unconditionally is what discarded the restored topic and reset the
     * scrollbar every time a level was left. */
    if (!adopt_owner &&
        (!snap_listbox_scroll_to_top(state, topic_listbox) ||
         !snap_listbox_first_enabled_index(state, topic_listbox, &first_index)))
        return 0;

    snap_exit_list_mode(state);
    snap_clear_selection(state);
    memset(walk, 0, sizeof(*walk));

    if (adopt_owner) {
        selected_index = owner_index;
    }
    else {
        if (first_index < 0)
            return 1;

        selected_index = first_index;
        {
            void *parameters[1];

            parameters[0] = &selected_index;
            (void)snap_invoke(state->owner, state->listbox_select_index_method,
                              topic_listbox, parameters, &ok);
        }
        if (!ok ||
            !snap_read_i32(state->owner, state->listbox_selected_index_method,
                           topic_listbox, &selected_index) ||
            selected_index != first_index ||
            !snap_listbox_scroll_to_top(state, topic_listbox))
            return 0;
    }

    snap_collect_panel(state, panel, usable, 0, walk);
    for (size_t index = 0; index < walk->target_count; ++index) {
        if (walk->metadata[index].is_list_row &&
            walk->metadata[index].listbox == topic_listbox &&
            walk->metadata[index].list_index == selected_index) {
            selected_target = index;
            target_found = 1;
            break;
        }
    }
    if (!target_found ||
        !snap_write_cursor(state, contract, &walk->targets[selected_target].rect,
                           1) ||
        !dfu_ui_snap_cursor_for_rect(
            &walk->targets[selected_target].rect, contract->surface_width,
            contract->surface_height, &state->selected_cursor_x,
            &state->selected_cursor_y))
        return 0;

    state->active_window = window;
    state->conversation_window = window;
    state->selected_identity = walk->targets[selected_target].identity;
    state->selected_listbox = topic_listbox;
    state->selected_list_index = selected_index;
    state->selected_is_list_row = 1;
    state->conversation_controller_selection_valid = 1;
    state->conversation_pointer_owned = 0;
    /* highlightedIndex is a separate owner hover field and survives
     * ClearItems().  Clear only this exact talk ListBox; the owner draw hook
     * repeats the same scoped correction at the consuming draw boundary. */
    (void)snap_clear_list_hover(state, topic_listbox);
    snap_enter_list_mode(state);
    return 1;
}

static int snap_prepare_conversation_topic_for_a(dfu_ui_snap *state)
{
    dfu_osk_ui_pointer_contract contract;
    dfu_ui_snap_rect usable;
    snap_walk walk;
    void *window = NULL;
    void *panel = NULL;
    void *topic_listbox;
    const snap_target_metadata *metadata;

    if (!state || !state->owner || state->conversation_pointer_owned ||
        !snap_owner_uses_controller_cursor(state) ||
        !snap_conversation_window(state, &contract, &window, &panel, &usable))
        return 0;
    topic_listbox = snap_find_conversation_topic_listbox(state, panel);
    if (!topic_listbox)
        return 0;

    /* A non-list snap target in this same talk window means the user has
     * already navigated to a left-side control.  Leave A on the established
     * pointer/button path instead of stealing it for the topic list.  An
     * absent or stale row identity, however, is precisely the initial/rebuild
     * boundary that must be rebased from owner SelectedIndex. */
    if (state->selected_identity != 0) {
        memset(&walk, 0, sizeof(walk));
        snap_collect_panel(state, panel, &usable, 0, &walk);
        metadata = snap_metadata_for_identity(&walk,
                                              state->selected_identity);
        if (metadata && (!metadata->is_list_row ||
                         metadata->listbox != topic_listbox))
            return 0;
    }

    memset(&walk, 0, sizeof(walk));
    if (!snap_synchronize_conversation_topic_selection(
            state, window, panel, &contract, &usable, &walk))
        return 0;
    return state->selected_is_list_row &&
           state->selected_listbox == topic_listbox;
}

static void snap_resynchronize_conversation_after_activation(
    dfu_ui_snap *state, void *activated_listbox)
{
    dfu_osk_ui_pointer_contract contract;
    dfu_ui_snap_rect usable;
    snap_walk walk;
    void *window = NULL;
    void *panel = NULL;
    void *topic_listbox;
    int32_t owner_selected_index;
    uintptr_t owner_item_identity;
    int32_t highlighted_index;

    if (!state || !activated_listbox || !snap_conversation_is_active(state) ||
        !snap_conversation_window(state, &contract, &window, &panel, &usable))
        return;
    topic_listbox = snap_find_conversation_topic_listbox(state, panel);
    if (topic_listbox != activated_listbox)
        return;
    /* A leaf Item activation updates the conversation answer list but does
     * not rebuild list_topic.  Preserve its owner scroll position and native
     * row.  Child/Previous rebuilds either change the owner-selected index or
     * allocate new ListBox.ListItem identities; those cases fall through to
     * the full owner-backed synchronizer. */
    if (snap_read_i32(state->owner, state->listbox_selected_index_method,
                      topic_listbox, &owner_selected_index) &&
        owner_selected_index == state->selected_list_index &&
        snap_listbox_item_identity_at(state, topic_listbox,
                                      owner_selected_index,
                                      &owner_item_identity) &&
        owner_item_identity == state->selected_identity) {
        if (state->listbox_highlighted_index_field &&
            snap_read_i32_field(state->owner, topic_listbox,
                                state->listbox_highlighted_index_field,
                                &highlighted_index) &&
            highlighted_index >= 0)
            (void)snap_clear_list_hover(state, topic_listbox);
        return;
    }
    memset(&walk, 0, sizeof(walk));
    if (!snap_synchronize_conversation_topic_selection(
            state, window, panel, &contract, &usable, &walk)) {
        /* The owner callback has already run.  If its list is temporarily not
         * reflectable, never retain a native row from the old list. */
        snap_exit_list_mode(state);
        snap_clear_selection(state);
    }
}

/* Bounded controller-cursor gate trace.  The R36S has no OS pointer, so the
 * guest cursor appears only while InputManager.OnGUI sees cursorVisible and
 * UsingController.  A missing cursor leaves no other receipt, and the two
 * gates are rewritten every frame by the owner.  Dormant unless
 * DFU_CURSOR_TRACE=1 and a diagnostic receipt is active; at most one line per
 * second and 120 lines per process. */
static int snap_cursor_trace_enabled(void)
{
    static int cached = -1;

    if (cached < 0) {
        const char *value = getenv("DFU_CURSOR_TRACE");
        cached = value && strcmp(value, "1") == 0 && dfu_diag_is_active() ? 1 : 0;
    }
    return cached;
}

static void snap_trace_cursor_gate(dfu_ui_snap *state, void *input_manager)
{
    static unsigned emitted;
    static unsigned gui_calls;
    static uint64_t next_ns;
    static int last_window;
    struct timespec now;
    uint64_t now_ns;
    int visible = -1;
    int using_cursor = -1;
    int using_controller = 0;
    int window;
    snap_vector2 position;
    snap_rect_value cursor_rect;
    void *cursor_texture = NULL;
    int32_t cursor_width = -1;
    int32_t cursor_height = -1;
    char detail[384];

    ++gui_calls;
    if (!snap_cursor_trace_enabled() || emitted >= 160u)
        return;
    if (clock_gettime(CLOCK_MONOTONIC, &now) != 0)
        return;
    now_ns = (uint64_t)now.tv_sec * UINT64_C(1000000000) +
             (uint64_t)now.tv_nsec;
    if (now_ns < next_ns)
        return;
    next_ns = now_ns + UINT64_C(1000000000);
    (void)snap_read_cursor_visible(state, input_manager, &visible);
    if (state->owner && state->cursor_using_controller_field)
        (void)snap_read_bool_field(state->owner, input_manager,
                                   state->cursor_using_controller_field,
                                   &using_cursor);
    if (state->owner && state->owner->using_controller_method)
        (void)snap_read_bool(state->owner,
                             state->owner->using_controller_method,
                             input_manager, &using_controller);
    memset(&position, 0, sizeof(position));
    memset(&cursor_rect, 0, sizeof(cursor_rect));
    if (state->owner && state->owner->api.field_get_value) {
        if (state->cursor_position_field)
            state->owner->api.field_get_value(input_manager,
                                              state->cursor_position_field,
                                              &position);
        if (state->cursor_rect_field)
            state->owner->api.field_get_value(input_manager,
                                              state->cursor_rect_field,
                                              &cursor_rect);
        if (state->cursor_width_field)
            state->owner->api.field_get_value(input_manager,
                                              state->cursor_width_field,
                                              &cursor_width);
        if (state->cursor_height_field)
            state->owner->api.field_get_value(input_manager,
                                              state->cursor_height_field,
                                              &cursor_height);
        /* The cursor texture is a serialized InputManager field.  A null
         * pointer here draws nothing while every gate above still reads 1,
         * which is otherwise indistinguishable from an occluded quad. */
        if (state->owner->input_manager_class &&
            state->owner->api.class_get_field_from_name) {
            static void *texture_field;
            if (!texture_field)
                texture_field = state->owner->api.class_get_field_from_name(
                    state->owner->input_manager_class,
                    "controllerCursorImage");
            if (texture_field)
                state->owner->api.field_get_value(input_manager, texture_field,
                                                  &cursor_texture);
        }
    }
    window = state->active_window ? 1 : 0;
    {
        unsigned char grant_value = 0;
        if (state->cursor_grant_field &&
            state->owner->api.field_get_value)
            state->owner->api.field_get_value(input_manager,
                                              state->cursor_grant_field,
                                              &grant_value);
        (void)snprintf(detail, sizeof(detail),
                       " event=gate visible=%d usingCursor=%d usingController=%d"
                       " mode=%d dormant=%d hover=%d window=%d down=%u calls=%u"
                       " grantValid=%d grant=%d stick=%d list=%d selrow=%d pfl=%d"
                       " pos=%.1f,%.1f rect=%.1f,%.1f,%.1f,%.1f texture=%p size=%d,%d",
                       visible, using_cursor, using_controller,
                       state->controller_mode, state->pointer_transition_dormant,
                       state->pointer_hover_suppressed, window,
                       state->input_down_mask, gui_calls,
                       state->cursor_grant_offset_valid,
                       grant_value != 0, state->cursor_pointer_latched,
                       state->list_mode, state->selected_is_list_row,
                       state->pointer_free_window != NULL,
                       position.x, position.y, cursor_rect.x, cursor_rect.y,
                       cursor_rect.width, cursor_rect.height, cursor_texture,
                       cursor_width, cursor_height);
    }
    ++emitted;
    dfu_diag_emit("cursor-gate", detail);
    if (window != last_window) {
        last_window = window;
        dfu_diag_emit("cursor-window", window ? "event=window top=1"
                                              : "event=window top=0");
    }
}

/* The spell book is a one-list window with its own selected row.  The pointer
 * is not the indicator there: hide it on entry, exactly like every other list,
 * and let real stick movement take it back.  A child MessageBox on top clears
 * this, so message boxes keep the normal pointer behaviour. */
/* The spell book, the save/load list and the talk topics are row-only
 * surfaces: the selected row is the indicator, so a pointer inherited from the
 * world must not light up beside it.  On entry the latch is cleared and the
 * owner's row is adopted; real stick movement still takes the pointer back,
 * exactly as in every other list. */
static void snap_pointer_free_observe_window(dfu_ui_snap *state)
{
    dfu_osk_ui_pointer_contract contract;
    dfu_ui_snap_rect usable;
    void *previous;
    void *window = NULL;
    void *panel = NULL;
    void *listbox = NULL;
    void *primary_field = NULL;
    void *secondary_field = NULL;
    void *window_class;
    int active;
    int32_t selected_index = -1;

    if (!state)
        return;
    previous = state->pointer_free_window;
    state->pointer_free_window = NULL;
    state->pointer_force_hidden = 0;
    state->vid_player_active = 0;
    if (!state->controller_mode || !state->owner ||
        !state->owner->api.object_get_class ||
        dfu_osk_is_visible(state->owner))
        return;
    if (!snap_get_navigation_contract(state, &contract) ||
        !snap_active_window(state, &contract, &window, &panel, &usable,
                            &active) ||
        !active || !window)
        return;
    window_class = state->owner->api.object_get_class(window);
    if (window_class && state->vid_player_window_class &&
        window_class == state->vid_player_window_class) {
        /* Video playback has no pointer navigation at all: hide the pointer
         * unconditionally, even after stick movement. */
        state->pointer_force_hidden = 1;
        state->vid_player_active = 1;
    } else if (window_class && state->message_box_class &&
               window_class == state->message_box_class) {
        int click_anywhere = 0;

        /* Only the buttonless click-anywhere notice (city greetings, shop
         * quality, holiday text) is pointer-free.  Boxes with real buttons
         * keep the pointer so Yes/No hit-testing stays untouched. */
        if (!state->message_box_click_anywhere_field ||
            !snap_read_bool_field(state->owner, window,
                                  state->message_box_click_anywhere_field,
                                  &click_anywhere) ||
            !click_anywhere)
            return;
        state->pointer_force_hidden = 1;
    } else if (window_class && window_class == state->spellbook_window_class) {
        primary_field = state->spellbook_listbox_field;
    } else if (state->save_window_class &&
               window_class == state->save_window_class) {
        primary_field = state->save_listbox_field;
    } else if (state->talk_window_class &&
               window_class == state->talk_window_class) {
        primary_field = state->talk_topic_listbox_field;
        secondary_field = state->talk_conversation_listbox_field;
    } else if (state->class_questions_window_class &&
               window_class == state->class_questions_window_class) {
        /* Class questionnaire: the parchment owns a/b/c through the D-pad,
         * so the pointer is sequestered without adopting a list row. */
    } else {
        return;
    }
    state->pointer_free_window = window;
    if (previous == window)
        return;
    state->cursor_pointer_latched = 0;
    if (!state->owner->api.field_get_value ||
        !state->listbox_selected_index_method)
        return;
    if (primary_field) {
        state->owner->api.field_get_value(window, primary_field, &listbox);
        if (!listbox ||
            !snap_read_i32(state->owner, state->listbox_selected_index_method,
                           listbox, &selected_index) ||
            selected_index < 0) {
            listbox = NULL;
            selected_index = -1;
        }
    }
    if (!listbox && secondary_field) {
        state->owner->api.field_get_value(window, secondary_field, &listbox);
        if (!listbox ||
            !snap_read_i32(state->owner, state->listbox_selected_index_method,
                           listbox, &selected_index) ||
            selected_index < 0) {
            listbox = NULL;
            selected_index = -1;
        }
    }
    if (listbox && selected_index >= 0) {
        uintptr_t identity = 0;
        state->selected_listbox = listbox;
        state->selected_list_index = selected_index;
        /* Anchor the row by identity, not by index: this surface has no
         * per-frame liveness pass, so the anchor is the only proof the cached
         * row still is the one the owner highlighted. */
        state->selected_identity =
            snap_listbox_item_identity_at(state, listbox, selected_index,
                                          &identity)
                ? identity
                : 0;
        state->selected_is_list_row = 1;
        snap_enter_list_mode(state);
    }
}

int dfu_ui_snap_owner_a_is_key(dfu_ui_snap *state)
{
    dfu_osk_ui_pointer_contract contract;
    dfu_ui_snap_rect usable;
    void *window = NULL;
    void *panel = NULL;
    int active = 0;

    if (!state || !state->controller_mode || !state->owner ||
        !state->class_questions_window_class ||
        !state->owner->api.object_get_class ||
        dfu_osk_is_visible(state->owner))
        return 0;
    if (!snap_get_navigation_contract(state, &contract) ||
        !snap_active_window(state, &contract, &window, &panel, &usable,
                            &active) ||
        !active || !window)
        return 0;
    return state->owner->api.object_get_class(window) ==
           state->class_questions_window_class;
}

/* A managed pointer move (a mouse event, a synthesized controller cursor, or a
 * managed reposition that is not the snap's own D-pad target) is genuine
 * pointer ownership.  The native left-stick callback is not the only source:
 * without this check the transition and hover gates stayed dormant and the
 * pointer stayed hidden until the player nudged the stick. */
static void snap_note_managed_pointer_move(dfu_ui_snap *state,
                                           void *input_manager)
{
    dfu_osk_ui_pointer_contract contract;
    int latched;

    if (!state || !state->controller_mode || !state->owner ||
        dfu_osk_is_visible(state->owner))
        return;
    latched = state->pointer_transition_dormant ||
              state->pointer_hover_suppressed ||
              state->pointer_stale_for_new_modal;
    if (!latched) {
        state->pointer_last_seen_valid = 0;
        return;
    }
    /* Lists own navigation; their D-pad path is qualified and must not be
     * retired by a reposition it performed itself. */
    if (state->list_mode)
        return;
    /* A held D-pad edge repositions the cursor through the owner.  That is
     * navigation, not pointer movement, and must not restore the pointer. */
    if (state->input_down_mask != 0u)
        return;
    if (!dfu_osk_get_ui_pointer_contract(state->owner, &contract) ||
        !isfinite(contract.x) || !isfinite(contract.y))
        return;
    if (state->pointer_last_seen_valid &&
        contract.x == state->pointer_last_seen_x &&
        contract.y == state->pointer_last_seen_y)
        return;
    {
        int had_seen = state->pointer_last_seen_valid;
        state->pointer_last_seen_x = contract.x;
        state->pointer_last_seen_y = contract.y;
        state->pointer_last_seen_valid = 1;
        /* The first observed position after a latch starts is a baseline, not
         * movement: the pre-latch position was not recorded. */
        if (!had_seen)
            return;
    }
    if (state->selected_is_list_row &&
        contract.x == state->selected_cursor_x &&
        contract.y == state->selected_cursor_y)
        return;
    snap_diag_marker(state, "MANAGED_POINTER_MOVE", NULL);
    /* Retire only the pointer-ownership latches.  Clearing the list selection
     * or exiting list mode here would race the owner observers that re-adopt
     * the current window's button/list row on this same boundary. */
    snap_release_pointer_transition(state);
    if (state->pointer_hover_suppressed)
        (void)snap_clear_pointer_hover_suppression(state, 0);
    if (state->pointer_stale_for_new_modal) {
        state->pointer_stale_for_new_modal = 0;
        state->modal_entry_pointer_valid = 0;
    }
    /* The transition save is the value observed before the latch and is often
     * 0.  A real pointer move must make the pointer visible in this frame, so
     * the observer cannot re-latch the hidden state. */
    if (input_manager)
        (void)snap_write_cursor_visible(state, input_manager, 1);
}

void dfu_ui_snap_note_frame_boundary(dfu_ui_snap *state)
{
    if (!state)
        return;
    ++state->pointer_walk_generation;
}

void dfu_ui_snap_owner_on_gui(void *input_manager)
{
    dfu_ui_snap *state = snap_owner_state;

    if (!state || !input_manager)
        return;
    snap_sync_console_cursor(state, input_manager);
    snap_note_managed_pointer_move(state, input_manager);
    /* A controller callback can open a MessageBox whose managed PushWindow
     * completes after the native button callback returns.  While the modal
     * pointer is stale, repeat the narrow pointer-field clear at the owner
     * boundary; otherwise retain the established idle observation behavior. */
    if (state->pointer_stale_for_new_modal ||
        (state->input_down_mask != 0u && !state->modal_window))
        snap_observe_modal_window(state);
    /* Apply the shared stale-pointer transition before an owner-specific
     * ListBox observer can admit a logical row.  List mode then adopts the
     * visibility save above without changing its established selection path. */
    snap_observe_pointer_transition(state, input_manager);
    snap_character_observe_window(state);
    snap_class_observe_window(state);
    snap_pointer_free_observe_window(state);
    snap_trade_observe_window(state);
#if DFU_UI_SNAP_PHASE45_STANDARD_LIST_RUNTIME == 1
    snap_standard_list_observe_window(state);
    state->standard_list_probe_armed = 0;
#else
    snap_phase44_food_list_observe_window(state);
#endif
    snap_npc_choice_observe_window(state);
    /* Publish the pointer grant for the managed late draw after the window
     * observers.  Rule: the pointer is the navigation indicator unless a list
     * owns the UI, where the selected row is the indicator and the pointer is
     * shown again only when the stick takes it back. */
    if (state->cursor_grant_offset_valid)
        (void)snap_write_cursor_grant(
            state, input_manager,
            /* List ownership hides the pointer; real stick movement takes it
             * back in the book exactly like every other list.  The book only
             * refuses the pointer it inherited from the world. */
            (state->cursor_pointer_latched ||
             (!state->list_mode && !state->pointer_free_window)) &&
                !state->pointer_force_hidden &&
                !dfu_osk_is_visible(state->owner) &&
                dfu_osk_get_console_open_state(state->owner) != 1);
    snap_trace_cursor_gate(state, input_manager);
    if (!state->list_mode || !state->selected_is_list_row)
        return;
    /* While the stick owns the pointer, leave its position and visibility to
     * the managed late draw: A on a row must not move or hide it. */
    if (!state->cursor_pointer_latched &&
        !snap_class_semantic_selection_active(state))
        (void)snap_apply_live_cursor(state, input_manager, 1);
    (void)snap_clear_list_hover(state, state->selected_listbox);
}

void dfu_ui_snap_owner_listbox_draw(void *listbox)
{
    dfu_ui_snap *state = snap_owner_state;

    if (!state || !listbox)
        return;
    if (state->pointer_transition_dormant &&
        listbox == state->pointer_transition_listbox) {
        /* The ordinary owner draw path can repopulate both component hover
         * and highlightedIndex from inherited coordinates.  Clear them even
         * before D-pad list admission; SelectedIndex remains untouched. */
        (void)snap_clear_component_pointer_state(state, listbox);
        (void)snap_clear_list_hover(state, listbox);
    }
    if (!state->list_mode || !state->selected_is_list_row ||
        listbox != state->selected_listbox)
        return;
    /* ListBox.Draw consumes highlightedIndex to choose the hover text color.
     * Clear only the selected owner ListBox at this exact draw boundary so
     * ordinary analog/pointer hover remains unchanged elsewhere. */
    (void)snap_clear_list_hover(state, listbox);
}

static nxloader_result snap_arm_owner_hooks(const char *module_path,
                                             nxloader_module *module,
                                             int include_on_gui)
{
#if defined(__aarch64__)
    const char *basename;
    const snap_owner_hook_profile *profile;
    unsigned char *target;
    nxloader_result result;

    if (!module_path || !module)
        return NXLOADER_EINVAL;
    basename = strrchr(module_path, '/');
    basename = basename ? basename + 1 : module_path;
    if (strcmp(basename, "libil2cpp.so") != 0)
        return NXLOADER_EINVAL;
    if (snap_owner_hook_profile_active &&
        !dfu_file_build_id_matches(module_path,
                                   snap_owner_hook_profile_active->build_id)) {
        dfu_input_failure_diagnostics_log(
            "hook name=ListBox.Draw vma=unresolved address=unresolved "
            "guard=not-run install=not-run reason=profile-mismatch");
        if (include_on_gui)
            dfu_input_failure_diagnostics_log(
                "hook name=InputManager.OnGUI vma=unresolved "
                "address=unresolved guard=not-run install=not-run "
                "reason=profile-mismatch");
        dfu_diag_emit("ui-snap-owner-hook", "skipped-profile-mismatch");
        return NXLOADER_EUNSUPPORTED;
    }
    profile = snap_owner_hook_profile_active;
    if (!profile) {
        profile = snap_find_owner_hook_profile(module_path);
        if (!profile) {
            dfu_input_failure_diagnostics_log(
                "hook name=ListBox.Draw vma=unresolved address=unresolved "
                "guard=not-run install=not-run reason=profile-not-found");
            if (include_on_gui)
                dfu_input_failure_diagnostics_log(
                    "hook name=InputManager.OnGUI vma=unresolved "
                    "address=unresolved guard=not-run install=not-run "
                    "reason=profile-not-found");
            dfu_diag_emit("ui-snap-owner-hook",
                          "skipped-build-id-mismatch");
            return NXLOADER_EUNSUPPORTED;
        }
        snap_owner_hook_profile_active = profile;
    }
    if (include_on_gui) {
        uint32_t stack_frame_size =
            snap_owner_hook_stack_frame_size(profile);

        if (stack_frame_size == 0) {
            dfu_diag_emit("ui-snap-owner-hook",
                          "on-gui-stack-frame-unsupported");
            return NXLOADER_EUNSUPPORTED;
        }
        dfu_ui_snap_owner_hook_stack_frame_size = stack_frame_size;
    }
    if (snap_owner_listbox_draw_hook_armed &&
        (!include_on_gui || snap_owner_hook_armed)) {
        dfu_input_failure_diagnostics_log(
            "hook name=ListBox.Draw vma=0x%llx address=already-installed "
            "guard=pass install=pass",
            (unsigned long long)profile->listbox_draw_vma);
        if (include_on_gui)
            dfu_input_failure_diagnostics_log(
                "hook name=InputManager.OnGUI vma=0x%llx "
                "address=already-installed guard=pass install=pass",
                (unsigned long long)profile->on_gui_vma);
        return NXLOADER_OK;
    }

    if (!snap_owner_listbox_draw_hook_armed) {
        int guard_passed;

        target = nxloader_module_vma_to_pointer(
            module, profile->listbox_draw_vma, sizeof(uint32_t));
        guard_passed = target &&
                       memcmp(target, profile->listbox_draw_guard,
                              sizeof(uint32_t)) == 0;
        if (!guard_passed) {
            dfu_input_failure_diagnostics_log(
                "hook name=ListBox.Draw vma=0x%llx address=%p "
                "guard=fail install=not-run",
                (unsigned long long)profile->listbox_draw_vma,
                (void *)target);
            if (include_on_gui)
                dfu_input_failure_diagnostics_log(
                    "hook name=InputManager.OnGUI vma=0x%llx "
                    "address=unresolved guard=not-run install=not-run "
                    "reason=listbox-hook-failed",
                    (unsigned long long)profile->on_gui_vma);
            dfu_diag_emit("ui-snap-owner-hook",
                          "listbox-draw-guard-failed");
            return NXLOADER_EBOUNDS;
        }
        dfu_ui_snap_listbox_draw_hook_continuation =
            (uintptr_t)target + sizeof(uint32_t);
        result = nxloader_module_install_hook(
            module, (uintptr_t)target,
            (uintptr_t)dfu_ui_snap_listbox_draw_hook_entry, sizeof(uint32_t));
        if (result != NXLOADER_OK) {
            char detail[160];

            dfu_input_failure_diagnostics_log(
                "hook name=ListBox.Draw vma=0x%llx address=%p "
                "guard=pass install=fail result=%s",
                (unsigned long long)profile->listbox_draw_vma,
                (void *)target, nxloader_result_string(result));
            if (include_on_gui)
                dfu_input_failure_diagnostics_log(
                    "hook name=InputManager.OnGUI vma=0x%llx "
                    "address=unresolved guard=not-run install=not-run "
                    "reason=listbox-hook-failed",
                    (unsigned long long)profile->on_gui_vma);
            (void)snprintf(detail, sizeof(detail),
                           "listbox-draw-install-failed vma=0x%llx result=%s",
                           (unsigned long long)
                               profile->listbox_draw_vma,
                           nxloader_result_string(result));
            dfu_diag_emit("ui-snap-owner-hook", detail);
            return result;
        }
        snap_owner_listbox_draw_hook_armed = 1;
        dfu_input_failure_diagnostics_log(
            "hook name=ListBox.Draw vma=0x%llx address=%p "
            "guard=pass install=pass",
            (unsigned long long)profile->listbox_draw_vma, (void *)target);
        {
            char detail[192];

            (void)snprintf(detail, sizeof(detail),
                           "armed build-id=%s method=ListBox.Draw vma=0x%llx",
                           profile->build_id,
                           (unsigned long long)profile->listbox_draw_vma);
            dfu_diag_emit("ui-snap-owner-hook", detail);
        }
    }

    if (include_on_gui && !snap_owner_hook_armed) {
        int guard_passed;

        target = nxloader_module_vma_to_pointer(
            module, profile->on_gui_vma, sizeof(uint32_t));
        guard_passed = target &&
                       memcmp(target, profile->on_gui_guard,
                              sizeof(uint32_t)) == 0;
        if (!guard_passed) {
            dfu_input_failure_diagnostics_log(
                "hook name=InputManager.OnGUI vma=0x%llx address=%p "
                "guard=fail install=not-run",
                (unsigned long long)profile->on_gui_vma, (void *)target);
            dfu_diag_emit("ui-snap-owner-hook", "on-gui-guard-failed");
            return NXLOADER_EBOUNDS;
        }
        dfu_ui_snap_owner_hook_continuation =
            (uintptr_t)target + sizeof(uint32_t);
        result = nxloader_module_install_hook(
            module, (uintptr_t)target,
            (uintptr_t)dfu_ui_snap_owner_hook_entry, sizeof(uint32_t));
        if (result != NXLOADER_OK) {
            char detail[160];

            dfu_input_failure_diagnostics_log(
                "hook name=InputManager.OnGUI vma=0x%llx address=%p "
                "guard=pass install=fail result=%s",
                (unsigned long long)profile->on_gui_vma, (void *)target,
                nxloader_result_string(result));
            (void)snprintf(detail, sizeof(detail),
                           "install-failed vma=0x%llx result=%s",
                           (unsigned long long)profile->on_gui_vma,
                           nxloader_result_string(result));
            dfu_diag_emit("ui-snap-owner-hook", detail);
            return result;
        }
        snap_owner_hook_armed = 1;
        dfu_input_failure_diagnostics_log(
            "hook name=InputManager.OnGUI vma=0x%llx address=%p "
            "guard=pass install=pass",
            (unsigned long long)profile->on_gui_vma, (void *)target);
        {
            char detail[192];

            (void)snprintf(detail, sizeof(detail),
                           "armed build-id=%s method=InputManager.OnGUI vma=0x%llx",
                           profile->build_id,
                           (unsigned long long)profile->on_gui_vma);
            dfu_diag_emit("ui-snap-owner-hook", detail);
        }
    }
    return NXLOADER_OK;
#else
    (void)module_path;
    (void)module;
    (void)include_on_gui;
    return NXLOADER_OK;
#endif
}

nxloader_result dfu_ui_snap_arm(const char *module_path,
                                nxloader_module *module)
{
    return snap_arm_owner_hooks(module_path, module, 1);
}

nxloader_result dfu_ui_snap_arm_listbox_draw(const char *module_path,
                                             nxloader_module *module)
{
    return snap_arm_owner_hooks(module_path, module, 0);
}

void dfu_ui_snap_init(dfu_ui_snap *state)
{
    if (!state)
        return;
    memset(state, 0, sizeof(*state));
    state->npc_choice_owner_index = DFU_UI_SNAP_NPC_CHOICE_NONE;
    state->selected_list_index = -1;
}

void dfu_ui_snap_bind(dfu_ui_snap *state, dfu_osk *owner)
{
    if (!state)
        return;
    dfu_ui_snap_init(state);
    state->owner = owner;
    snap_owner_state = state;
}

void dfu_ui_snap_reset(dfu_ui_snap *state)
{
    dfu_osk *owner;

    if (!state)
        return;
    /* Teardown must not inherit a suppression-time hide: force visible. */
    snap_clear_pointer_hover_suppression(state, 1);
    snap_forget_pointer_transition(state);
    snap_exit_list_mode(state);
    snap_restore_console_cursor(state);
    owner = state->owner;
    dfu_ui_snap_init(state);
    state->owner = owner;
}

void dfu_ui_snap_cancel_modal(dfu_ui_snap *state)
{
    if (!state)
        return;
    state->cursor_pointer_latched = 0;
    snap_forget_pointer_transition(state);
    /* The OSK path resets the native input contract and owns all physical
     * levels while visible.  Drop the conversation edge state with that
     * reset, preventing a shoulder released inside the OSK from becoming a
     * stale fence after the modal closes. */
    state->conversation_level_mask = 0;
    state->conversation_owned_mask = 0;
    state->conversation_window = NULL;
    state->conversation_left_index_valid = 0;
    state->conversation_controller_selection_valid = 0;
    state->conversation_pointer_owned = 0;
    state->inventory_level_mask = 0;
    state->inventory_owned_mask = 0;
    state->inventory_window = NULL;
    state->inventory_owner_kind = SNAP_INVENTORY_OWNER_NONE;
    state->inventory_a_owned = 0;
    snap_inventory_forget_selection(state);
    state->trade_level_mask = 0;
    state->trade_owned_mask = 0;
    snap_trade_forget_window(state);
    state->npc_choice_window = NULL;
    state->npc_choice_talk_button = NULL;
    state->npc_choice_owner_index = DFU_UI_SNAP_NPC_CHOICE_NONE;
    state->npc_choice_pointer_owned = 0;
    state->npc_choice_default_armed = 0;
    state->npc_choice_a_owned = 0;
    state->npc_choice_blocked_mask &= state->input_down_mask;
    /* owned_dpad_mask and npc_choice_blocked_dpad_mask are direction-indexed
     * (bit 0..3 is UP..RIGHT), not button-indexed, so they cannot be filtered
     * with the held-level mask. */
    state->npc_choice_blocked_dpad_mask = 0;
    state->npc_choice_saved_identity = 0;
    state->npc_choice_child_seen = 0;
    state->npc_choice_room_focus_done = 0;
    state->standard_list_window = NULL;
    state->standard_listbox = NULL;
    state->standard_list_parent = NULL;
    state->standard_list_blocked_mask &= state->input_down_mask;
    state->standard_list_pointer_owned = 0;
    state->standard_list_needs_direction = 0;
    state->standard_list_probe_armed = 0;
    state->single_list_window = NULL;
    state->single_list_listbox = NULL;
    state->single_list_pointer_owned = 0;
    state->a_press_window = NULL;
    state->a_was_down = 0;
    state->automap_level_mask = 0;
    state->automap_owned_mask = 0;
    snap_automap_forget_window(state);
    snap_travel_map_forget_window(state);
    state->travelmap_button_level_mask = 0u;
    state->travelmap_button_owned_mask = 0u;
    snap_fast_travel_forget_window(state);
    state->fast_travel_stick_level_mask = 0u;
    state->owned_dpad_mask = 0;
    snap_character_mark_child(state);
    snap_exit_list_mode(state);
    snap_stop_repeat(state);
    /* The OSK owns every physical level while it is visible and reaches this
     * reset on each button edge and on every poll.  A level that is still held
     * is a carried press, not a fresh one: dropping its fence here is what
     * lets the release of the button that closed the OSK activate the row or
     * window underneath.  Keep exactly the fences whose button is still down;
     * their real releases still clear them. */
    state->confirmation_owned_mask &= state->input_down_mask;
    state->modal_blocked_mask &= state->input_down_mask;
    state->modal_window = NULL;
    state->pointer_stale_for_new_modal = 0;
    state->modal_entry_pointer_x = 0.0f;
    state->modal_entry_pointer_y = 0.0f;
    state->modal_entry_pointer_valid = 0;
    state->class_window = NULL;
    state->class_pointer_owned = 0;
    state->class_a_armed = 0;
    snap_clear_selection(state);
    state->active_window = NULL;
}

void dfu_ui_snap_note_cursor_moved(dfu_ui_snap *state)
{
    int inventory_active;
    int modal_pointer_moved = 1;
    void *pointer_hover_input_manager;
    int pointer_hover_was_suppressed;

    if (!state)
        return;
    pointer_hover_input_manager = state->pointer_hover_input_manager;
    pointer_hover_was_suppressed = state->pointer_hover_suppressed;
    snap_release_pointer_transition(state);
    /* This callback is reached only for a real nonzero cursor movement from
     * the graphics input bridge.  It is the sole handoff that retires the
     * inherited modal pointer-stale state. */
    if (state->pointer_stale_for_new_modal &&
        state->modal_entry_pointer_valid && state->owner) {
        dfu_osk_ui_pointer_contract contract;

        if (dfu_osk_get_ui_pointer_contract(state->owner, &contract) &&
            isfinite(contract.x) && isfinite(contract.y) &&
            contract.x == state->modal_entry_pointer_x &&
            contract.y == state->modal_entry_pointer_y)
            modal_pointer_moved = 0;
    }
    if (state->pointer_stale_for_new_modal && !modal_pointer_moved)
        return;
    if (pointer_hover_was_suppressed)
        snap_clear_pointer_hover_suppression(state, 0);
    if (state->pointer_stale_for_new_modal) {
        state->pointer_stale_for_new_modal = 0;
        state->modal_entry_pointer_valid = 0;
        snap_diag_marker(state, "MODAL_POINTER_REAL_MOVE", NULL);
    }
    if (state->controller_mode && state->owner &&
        !dfu_osk_is_visible(state->owner))
        snap_character_observe_window(state);
    if (state->character_sheet_session_active &&
        !state->character_sheet_child_active &&
        (state->active_window == state->character_sheet_window ||
         state->character_sheet_return_pending))
        snap_character_forget_selection(state);
    /* Discover the exact owner window before handing control back to the
     * pointer route.  This keeps a first analog movement inside a newly
     * opened talk window distinct from unrelated gameplay movement, without
     * changing global mouse behavior. */
    if (state->controller_mode && state->owner &&
        !dfu_osk_is_visible(state->owner))
        snap_conversation_observe_window(state);
    if (state->controller_mode && state->owner &&
        !dfu_osk_is_visible(state->owner))
        snap_trade_observe_window(state);
    if (state->controller_mode && state->owner &&
        !dfu_osk_is_visible(state->owner))
        snap_inventory_observe_window(state);
#if DFU_UI_SNAP_PHASE45_STANDARD_LIST_RUNTIME == 1
    if (state->standard_list_window && state->controller_mode && state->owner &&
        !dfu_osk_is_visible(state->owner)) {
        dfu_osk_ui_pointer_contract contract;
        dfu_ui_snap_rect usable;
        void *window = NULL;
        void *panel = NULL;
        void *listbox = NULL;

        if (snap_standard_list_window(state, &contract, &window, &panel,
                                      &usable, &listbox) &&
            window == state->standard_list_window &&
            listbox == state->standard_listbox)
            state->standard_list_pointer_owned = 1;
    }
#else
    if (state->standard_list_window && state->controller_mode && state->owner &&
        !dfu_osk_is_visible(state->owner)) {
        dfu_osk_ui_pointer_contract contract;
        dfu_ui_snap_rect usable;
        void *window = NULL;
        void *panel = NULL;
        void *listbox = NULL;

        if (snap_phase44_food_list_window(state, &contract, &window, &panel,
                                          &usable, &listbox) &&
            window == state->standard_list_window &&
            listbox == state->standard_listbox)
            state->standard_list_pointer_owned = 1;
    }
#endif
#if DFU_UI_SNAP_PHASE45_STANDARD_LIST_RUNTIME == 3
    /* Once Candidate C has explicitly admitted an exact picker, a real
     * pointer movement hands ownership back without re-resolving the managed
     * picker contract.  The next fresh D-pad edge re-admits/reclaims it. */
    if (state->standard_list_window && state->standard_list_probe_armed)
        state->standard_list_pointer_owned = 1;
#endif
    snap_single_list_note_cursor_moved(state);
    if (state->controller_mode && state->owner &&
        !dfu_osk_is_visible(state->owner))
        snap_npc_choice_note_cursor_moved(state);
    if (state->controller_mode && state->owner &&
        !dfu_osk_is_visible(state->owner))
        snap_class_note_cursor_moved(state);
    if (state->conversation_window)
        state->conversation_pointer_owned = 1;
    inventory_active = state->inventory_window != NULL;
    if (inventory_active)
        state->inventory_pointer_owned = 1;
    state->conversation_left_index_valid = 0;
    state->conversation_controller_selection_valid = 0;
    snap_exit_list_mode(state);
    snap_stop_repeat(state);
    snap_clear_selection(state);
    if (inventory_active)
        state->inventory_pointer_owned = 1;
    if (pointer_hover_was_suppressed && pointer_hover_input_manager)
        (void)snap_write_cursor_visible(state, pointer_hover_input_manager, 1);
}

void dfu_ui_snap_note_cursor_input_moved(dfu_ui_snap *state)
{
    if (!state)
        return;
    /* The stick owns the pointer from this moment until a D-pad press or a
     * list entry takes it back. */
    state->cursor_pointer_latched = 1;
    /* Native axis activity arrives before the managed InputManager updates
     * controllerCursorPosition.  Release the transition gate immediately,
     * then retire the older MessageBox coordinate fence as this is an
     * authoritative real movement rather than an unchanged-coordinate probe. */
    snap_release_pointer_transition(state);
    if (state->pointer_stale_for_new_modal) {
        state->pointer_stale_for_new_modal = 0;
        state->modal_entry_pointer_valid = 0;
        snap_diag_marker(state, "MODAL_POINTER_REAL_MOVE", NULL);
    }
    dfu_ui_snap_note_cursor_moved(state);
}

int dfu_ui_snap_controller_cursor_dormant(const dfu_ui_snap *state)
{
    return state && (state->pointer_transition_dormant ||
                     state->pointer_hover_suppressed);
}

int dfu_ui_snap_vid_player_active(const dfu_ui_snap *state)
{
    return state && state->vid_player_active;
}

void dfu_ui_snap_set_controller_mode(dfu_ui_snap *state, int enabled)
{
    if (!state)
        return;
    if (!enabled)
        /* Leaving controller mode must not keep a snap-owned hide. */
        snap_clear_pointer_hover_suppression(state, 1);
    state->controller_mode = enabled != 0;
    if (!state->controller_mode) {
        dfu_ui_snap_cancel_modal(state);
        snap_character_forget_session(state);
    }
}

/* Windows whose exact owner class already has dedicated controller
 * arbitration.  The generic single-list surface must never take those over,
 * and a live exact-owner session excludes its own window even before the
 * class pointer for that owner has been resolved. */
static int snap_window_has_dedicated_owner(dfu_ui_snap *state, void *window)
{
    dfu_osk *owner;
    void *klass;

    if (!state || !window || !state->owner)
        return 1;
    owner = state->owner;
    if (!owner->api.object_get_class)
        return 1;
    klass = owner->api.object_get_class(window);
    if (!klass)
        return 1;
    if (klass == state->class_select_window_class ||
        klass == state->character_sheet_window_class ||
        klass == state->message_box_class ||
        klass == state->talk_window_class ||
        klass == state->automap_window_class ||
        klass == state->automap_exterior_window_class ||
        klass == state->travel_map_window_class ||
        klass == state->fast_travel_popup_class ||
        klass == state->inventory_window_class ||
        klass == state->item_maker_window_class ||
        klass == state->trade_window_class ||
        klass == state->tavern_window_class ||
        klass == state->setup_wizard_window_class ||
        klass == state->list_picker_window_class)
        return 1;
    for (unsigned index = 0; index < DFU_UI_SNAP_NPC_CHOICE_OWNER_COUNT;
         ++index) {
        if (klass == state->npc_choice_window_classes[index])
            return 1;
    }
    return (state->standard_list_window == window) ||
           (state->class_window == window) ||
           (state->conversation_window == window) ||
           (state->npc_choice_window == window) ||
           (state->inventory_window == window) ||
           (state->trade_window == window) ||
           (state->fast_travel_window == window) ||
           (state->travel_map_window == window) ||
           (state->automap_window == window);
}

/* Adopt the owner SelectedIndex row of a fresh single-ListBox window and park
 * the inherited controller pointer inside that row rectangle.  ListBox
 * activation, a synthesized pointer click, and the existing compare_cursor
 * handoff then all resolve to the same logical row. */
static int snap_single_list_establish_selection(
    dfu_ui_snap *state, void *window, void *panel,
    const dfu_osk_ui_pointer_contract *contract,
    const dfu_ui_snap_rect *usable, void *listbox, snap_walk *walk,
    int allow_rebase)
{
    int32_t selected_index;
    int32_t first_enabled = -1;
    int selected_enabled = 0;
    size_t target_index;

    if (!state || !state->owner || !window || !panel || !contract || !usable ||
        !listbox || !walk || !state->listbox_selected_index_method)
        return 0;
    if (!snap_read_i32(state->owner, state->listbox_selected_index_method,
                       listbox, &selected_index))
        return 0;
    if (selected_index < 0 ||
        !snap_listbox_index_enabled(state, listbox, selected_index,
                                    &selected_enabled) ||
        !selected_enabled) {
        /* An activation edge must never invent a row: the owner-visible
         * selection is the only thing A may act on.  Save mode opens with
         * SelectedIndex = -1, and rebasing it there would run the owner
         * OnSelectItem handler and replace the typed save name.  A D-pad edge
         * is different: it is the player asking the list for a starting row,
         * so it may fall back to the first enabled row.  An all-disabled list
         * stays on the generic geometry path. */
        if (!allow_rebase)
            return 0;
        if (!snap_listbox_first_enabled_index(state, listbox, &first_enabled) ||
            first_enabled < 0)
            return 0;
        selected_index = first_enabled;
    }
    /* Scroll the owner viewport before the row rectangle is derived, so the
     * adopted row really is present in the collected walk. */
    (void)snap_reveal_list_selection(state, listbox, selected_index);
    memset(walk, 0, sizeof(*walk));
    snap_collect_panel(state, panel, usable, 0, walk);
    if (walk->overflow || walk->listbox_invalid || walk->listbox_count != 1u ||
        walk->first_listbox != listbox ||
        !snap_standard_list_find_target(walk, listbox, selected_index,
                                        &target_index))
        return 0;
    if (!snap_select_list_target(state, &walk->metadata[target_index]))
        return 0;
    if (!snap_write_cursor(state, contract, &walk->targets[target_index].rect,
                           0))
        return 0;
    snap_clear_selection(state);
    state->active_window = window;
    state->selected_identity = walk->targets[target_index].identity;
    state->selected_listbox = listbox;
    state->selected_list_index = selected_index;
    state->selected_is_list_row = 1;
    state->single_list_pointer_owned = 0;
    state->selected_cursor_x = state->live_cursor_x;
    state->selected_cursor_y = state->live_cursor_y;
    snap_enter_list_mode(state);
    if (!snap_clear_list_hover(state, listbox))
        /* Pointer-hover state is best effort here: the owner ListBox.Draw
         * hook clears it again for the list owned by list mode. */
        snap_diag_marker(state, "SINGLE_LIST_HOVER_CLEAR_FAILED", NULL);
    return 1;
}

/* Admit a window whose live panel exposes exactly one ListBox as list-first.
 * Deliberately class-agnostic: every owner that already has dedicated
 * arbitration is rejected in snap_window_has_dedicated_owner(), so only
 * otherwise unhandled single-list popups enter this path.  Returns 1 with
 * *listbox_out set while that list is live; *listbox_out stays NULL otherwise
 * and the established generic geometry walker keeps full authority. */
static int snap_single_list_admit(
    dfu_ui_snap *state, void *window, void *panel,
    const dfu_osk_ui_pointer_contract *contract,
    const dfu_ui_snap_rect *usable, snap_walk *walk, int allow_rebase,
    int reclaim_vertical, void **listbox_out)
{
    void *listbox;
    int is_new;

    if (listbox_out)
        *listbox_out = NULL;
    if (!state || !state->owner || !window || !panel || !contract || !usable ||
        !walk || !listbox_out || !state->listbox_selected_index_method ||
        !state->listbox_select_index_method)
        return 0;
    if (snap_window_has_dedicated_owner(state, window))
        return 0;
    if (walk->overflow || walk->listbox_invalid || walk->listbox_count != 1u ||
        !walk->first_listbox)
        return 0;
    listbox = walk->first_listbox;
    if (!snap_listbox_contract_ready(state, listbox))
        return 0;

    is_new = state->single_list_window != window ||
             state->single_list_listbox != listbox;
    if (is_new) {
        if (state->active_window != window ||
            state->selected_listbox != listbox) {
            snap_exit_list_mode(state);
            snap_clear_selection(state);
            state->active_window = window;
            snap_stop_repeat(state);
        }
        state->single_list_window = window;
        state->single_list_listbox = listbox;
        state->single_list_pointer_owned = 0;
    } else if (state->single_list_pointer_owned) {
        if (!reclaim_vertical) {
            /* Real pointer movement owns the surface until a fresh D-pad
             * edge reclaims it.  Horizontal edges are not a reclaim. */
            *listbox_out = listbox;
            return 1;
        }
        /* A fresh vertical edge reclaims the list.  The analog handoff
         * cleared the selection, so re-adopting the owner row here is the
         * only way the surface comes back without the flat geometry walker. */
        state->single_list_pointer_owned = 0;
    } else if (state->active_window == window &&
               state->selected_identity != 0 &&
               !state->selected_is_list_row) {
        /* The player deliberately left the list for an owner Button with a
         * horizontal edge.  Keep that target so a later vertical edge does
         * not pull the selection back into the list. */
        *listbox_out = listbox;
        return 1;
    } else if (snap_standard_list_selection_is_live(state, listbox)) {
        *listbox_out = listbox;
        return 1;
    }
    *listbox_out = listbox;
    if (!snap_single_list_establish_selection(state, window, panel, contract,
                                              usable, listbox, walk,
                                              allow_rebase)) {
        /* Fail closed to the generic walker; do not latch a native row that
         * the owner did not validate. */
        state->single_list_window = NULL;
        state->single_list_listbox = NULL;
        state->single_list_pointer_owned = 0;
        return 0;
    }
    return 1;
}

/* Synchronise the adopted list origin and re-collect the walk before the
 * caller advances through snap_advance_list_row().  This is the generic twin
 * of snap_standard_list_prepare_selection() and never writes the standard
 * list owner state. */
static int snap_single_list_prepare_selection(
    dfu_ui_snap *state, void *window, void *panel,
    const dfu_osk_ui_pointer_contract *contract,
    const dfu_ui_snap_rect *usable, dfu_ui_snap_direction direction,
    snap_walk *walk, int *edge_consumed)
{
    int32_t selected_index;
    int32_t target_index;
    size_t target_walk_index;
    int selected_enabled = 0;
    int invalid_origin;
    int ok;

    if (edge_consumed)
        *edge_consumed = 0;
    if (!state || !state->owner || !window || !panel || !contract || !usable ||
        !walk || !edge_consumed || !state->single_list_listbox ||
        (direction != DFU_UI_SNAP_UP && direction != DFU_UI_SNAP_DOWN) ||
        !snap_read_i32(state->owner, state->listbox_selected_index_method,
                       state->single_list_listbox, &selected_index))
        return 0;
    invalid_origin = selected_index < 0 ||
                     !snap_listbox_index_enabled(state,
                                                 state->single_list_listbox,
                                                 selected_index,
                                                 &selected_enabled) ||
                     !selected_enabled;
    target_index = selected_index;
    if (invalid_origin) {
        if (direction == DFU_UI_SNAP_DOWN)
            ok = snap_listbox_first_enabled_index(
                state, state->single_list_listbox, &target_index);
        else
            ok = snap_listbox_last_enabled_index(
                state, state->single_list_listbox, &target_index);
        if (!ok || target_index < 0) {
            *edge_consumed = 1;
            state->active_window = window;
            snap_exit_list_mode(state);
            snap_clear_selection(state);
            return 1;
        }
    }
    if (!snap_reveal_list_selection(state, state->single_list_listbox,
                                    target_index))
        /* SelectNext/SelectPrevious may already have applied its own scroll;
         * an unreflectable viewport must not swallow the row change. */
        snap_diag_marker(state, "SINGLE_LIST_REVEAL_UNAVAILABLE", NULL);
    memset(walk, 0, sizeof(*walk));
    snap_collect_panel(state, panel, usable, 0, walk);
    if (walk->overflow || walk->listbox_invalid ||
        walk->first_listbox != state->single_list_listbox ||
        !snap_standard_list_find_target(walk, state->single_list_listbox,
                                        target_index, &target_walk_index)) {
        *edge_consumed = 1;
        return 1;
    }
    if (state->selected_identity != walk->targets[target_walk_index].identity ||
        state->selected_listbox != state->single_list_listbox ||
        state->selected_list_index != target_index ||
        !state->selected_is_list_row) {
        if (!snap_standard_list_commit_selection(
                state, window, state->single_list_listbox, target_index, walk,
                contract, usable))
            return 0;
    }
    *edge_consumed = invalid_origin;
    return 1;
}

/* O(1) lifetime guard for an adopted surface.  It performs no geometry
 * reflection: it only retires the cached window (and restores the inherited
 * cursor visibility) once that window is no longer the live TopWindow, so a
 * list-mode cursor can never outlive its owner. */
static void snap_single_list_observe_window(dfu_ui_snap *state)
{
    dfu_osk_ui_pointer_contract contract;
    dfu_ui_snap_rect usable;
    void *window = NULL;
    void *panel = NULL;
    int active = 0;

    if (!state || !state->single_list_window || !state->owner ||
        !state->controller_mode)
        return;
    if (snap_get_navigation_contract(state, &contract) &&
        snap_active_window(state, &contract, &window, &panel, &usable,
                           &active) &&
        active && window == state->single_list_window)
        return;
    if (state->active_window == state->single_list_window) {
        /* Retire the cached owner pointer together with the list, exactly as
         * snap_standard_list_forget_window() does, so no stale window stays
         * in the state after the owner was destroyed. */
        state->active_window = NULL;
        if (state->selected_listbox == state->single_list_listbox) {
            snap_exit_list_mode(state);
            snap_clear_selection(state);
            snap_stop_repeat(state);
        }
    }
    state->single_list_window = NULL;
    state->single_list_listbox = NULL;
    state->single_list_pointer_owned = 0;
}

/* A real analog/mouse movement hands pointer ownership back to the owner
 * cursor immediately.  The next fresh D-pad edge reclaims the list and
 * re-adopts the owner SelectedIndex row. */
static void snap_single_list_note_cursor_moved(dfu_ui_snap *state)
{
    if (!state || !state->single_list_window || !state->controller_mode ||
        !state->owner || dfu_osk_is_visible(state->owner))
        return;
    state->single_list_pointer_owned = 1;
    if (state->active_window == state->single_list_window &&
        state->selected_listbox == state->single_list_listbox &&
        state->selected_is_list_row) {
        snap_exit_list_mode(state);
        snap_clear_selection(state);
    }
}

/* Slider edit-mode indication: BaseScreenComponent draws its
 * MouseOverBackgroundColor as a filled rect behind the component while
 * the (parked) cursor is over it.  On edit entry we save the slider's
 * current wash colour, paint a strong burgundy one (contrasts with the
 * yellow thumb), and restore the saved
 * colour on every exit path, so the box exists exactly while editing
 * and the owner's own focus wash (where present) survives untouched. */
static void snap_slider_edit_restore_highlight(dfu_ui_snap *state)
{
    snap_color_value color;

    if (!state || !state->slider_edit_highlight_applied)
        return;
    state->slider_edit_highlight_applied = 0;
    if (!state->slider_edit_component ||
        !state->component_mouse_over_bg_set_method)
        return;
    if (state->slider_edit_saved_color_valid)
        memcpy(&color, state->slider_edit_saved_color, sizeof(color));
    else
        memset(&color, 0, sizeof(color));
    (void)snap_write_color(state->owner,
                           state->component_mouse_over_bg_set_method,
                           state->slider_edit_component, &color);
}

static void snap_slider_edit_end(dfu_ui_snap *state)
{
    if (!state)
        return;
    snap_slider_edit_restore_highlight(state);
    state->slider_edit_active = 0;
    state->slider_edit_component = NULL;
    state->slider_edit_saved_color_valid = 0;
}

/* The owner builds (419+) paint a light focus wash on wizard/Advanced
 * controls; the parked controller cursor already shows focus, so strip
 * the wash colour from every collected control on DPad presses.  The
 * slider edit highlight uses the same property at runtime and is
 * unaffected (it is applied after this strip on A entry). */
static void snap_strip_wizard_focus_wash(dfu_ui_snap *state,
                                         const snap_walk *walk)
{
    snap_color_value clear_color = { 0.0f, 0.0f, 0.0f, 0.0f };
    snap_color_value current;

    if (!state || !walk || !state->owner ||
        !state->component_mouse_over_bg_get_method ||
        !state->component_mouse_over_bg_set_method)
        return;
    for (size_t index = 0; index < walk->target_count; ++index) {
        void *component = (void *)(uintptr_t)walk->targets[index].identity;

        if (!component)
            continue;
        if (snap_read_color(state->owner,
                            state->component_mouse_over_bg_get_method,
                            component, &current) &&
            current.a > 0.0f)
            (void)snap_write_color(state->owner,
                                   state->component_mouse_over_bg_set_method,
                                   component, &clear_color);
    }
}

static void snap_slider_edit_apply_highlight(dfu_ui_snap *state,
                                             void *component)
{
    snap_color_value highlight = { 0.55f, 0.05f, 0.16f, 0.85f };
    snap_color_value current;

    if (!state || !state->owner || !component ||
        !state->component_mouse_over_bg_set_method)
        return;
    state->slider_edit_saved_color_valid = 0;
    if (state->component_mouse_over_bg_get_method &&
        snap_read_color(state->owner, state->component_mouse_over_bg_get_method,
                        component, &current)) {
        memcpy(state->slider_edit_saved_color, &current, sizeof(current));
        state->slider_edit_saved_color_valid = 1;
    }
    if (snap_write_color(state->owner,
                         state->component_mouse_over_bg_set_method, component,
                         &highlight))
        state->slider_edit_highlight_applied = 1;
}

/* Step a HorizontalSlider by one unit through its Value property.  The
 * setter funnels through SetScrollIndex, so clamping, indicator text and
 * OnScroll all behave exactly like a genuine user step in every mode
 * (choices index, int units, float tenths). */
static int snap_step_wizard_slider(dfu_ui_snap *state, void *component,
                                   int delta)
{
    int32_t value;
    int32_t target;
    int32_t verify;
    void *parameters[1];
    int ok;

    if (!state || !state->owner || !component ||
        !state->slider_get_value_method || !state->slider_set_value_method)
        return -1;
    if (!snap_read_i32(state->owner, state->slider_get_value_method,
                       component, &value))
        return -1;
    target = value + delta;
    parameters[0] = &target;
    (void)snap_invoke(state->owner, state->slider_set_value_method, component,
                      parameters, &ok);
    if (!ok)
        return -1;
    if (!snap_read_i32(state->owner, state->slider_get_value_method,
                       component, &verify))
        return -1;
    /* Tri-state: 1 = moved, 0 = clamped at a bound (still a successful
     * edit-mode step), -1 = read/invoke failure. */
    return verify != value ? 1 : 0;
}

/* Park the controller cursor at the slider thumb centre so edit mode is
 * visible as the value changes.  Falls back to rect centre when the thumb
 * geometry fields are unavailable.  Mirrors HorizontalSlider.DrawSlider:
 * thumbW = max(10, rect.w * display/total), thumbX = scroll*(w-thumbW) /
 * (total-display), all in screen units. */
static int snap_park_slider_thumb(dfu_ui_snap *state, void *component)
{
    dfu_osk_ui_pointer_contract contract;
    dfu_ui_snap_rect rect;
    dfu_ui_snap_rect point;
    int32_t scroll = 0;
    int32_t total = 0;
    int32_t display = 0;
    float thumb_width;
    float thumb_offset;
    float center_x;

    if (!state || !state->owner || !component ||
        !state->component_rectangle_method)
        return 0;
    if (!snap_get_navigation_contract(state, &contract)) {
        memset(&contract, 0, sizeof(contract));
        if (!dfu_osk_get_ui_surface_contract(state->owner,
                                             &contract.surface_width,
                                             &contract.surface_height))
            return 0;
    }
    if (!snap_read_rect(state->owner, state->component_rectangle_method,
                        component, &rect))
        return 0;
    if (!state->slider_scroll_field || !state->slider_total_field ||
        !state->slider_display_field ||
        !snap_read_i32_field(state->owner, component,
                             state->slider_scroll_field, &scroll) ||
        !snap_read_i32_field(state->owner, component,
                             state->slider_total_field, &total) ||
        !snap_read_i32_field(state->owner, component,
                             state->slider_display_field, &display) ||
        total <= display || display <= 0) {
        if (!snap_write_cursor(state, &contract, &rect, 0))
            return 0;
        state->selected_cursor_x = state->live_cursor_x;
        state->selected_cursor_y = state->live_cursor_y;
        return 1;
    }
    thumb_width = rect.width * (float)display / (float)total;
    if (thumb_width < 10.0f)
        thumb_width = 10.0f;
    if (thumb_width > rect.width)
        thumb_width = rect.width;
    thumb_offset = (float)scroll * (rect.width - thumb_width) /
                   (float)(total - display);
    if (thumb_offset < 0.0f)
        thumb_offset = 0.0f;
    if (thumb_offset > rect.width - thumb_width)
        thumb_offset = rect.width - thumb_width;
    center_x = rect.x + thumb_offset + thumb_width * 0.5f;
    point.x = center_x - 1.0f;
    point.y = rect.y;
    point.width = 2.0f;
    point.height = rect.height;
    if (point.x < rect.x)
        point.x = rect.x;
    if (point.x > rect.x + rect.width - 2.0f)
        point.x = rect.x + rect.width - 2.0f;
    if (!snap_write_cursor(state, &contract, &point, 0))
        return 0;
    state->selected_cursor_x = state->live_cursor_x;
    state->selected_cursor_y = state->live_cursor_y;
    return 1;
}

static void snap_setup_wizard_clear_state(dfu_ui_snap *state)
{
    if (!state)
        return;
    state->setup_wizard_window = NULL;
    state->setup_wizard_resolution_listbox = NULL;
    state->setup_wizard_quality_listbox = NULL;
    state->setup_wizard_test_button = NULL;
    state->setup_wizard_focus = -1;
    state->setup_wizard_pointer_owned = 0;
    /* NOTE: slider edit state is deliberately not cleared here.  This
     * helper also runs on every admit failure inside the wizard Options
     * stage (list contract unavailable), where an active edit must
     * survive; real window close clears it in the observer below. */
}

static int snap_setup_wizard_fetch_objects(dfu_ui_snap *state, void *window,
                                           void **resolution_out,
                                           void **quality_out,
                                           void **test_out)
{
    void *resolution = NULL;
    void *quality = NULL;
    void *test_button = NULL;

    if (!state || !state->owner || !window || !resolution_out ||
        !quality_out || !test_out ||
        !state->setup_wizard_resolution_list_field ||
        !state->setup_wizard_quality_list_field ||
        !state->setup_wizard_test_button_field ||
        !state->owner->api.field_get_value)
        return 0;
    state->owner->api.field_get_value(
        window, state->setup_wizard_resolution_list_field, &resolution);
    state->owner->api.field_get_value(
        window, state->setup_wizard_quality_list_field, &quality);
    state->owner->api.field_get_value(
        window, state->setup_wizard_test_button_field, &test_button);
    if (!resolution || !quality || !test_button)
        return 0;
    *resolution_out = resolution;
    *quality_out = quality;
    *test_out = test_button;
    return 1;
}

static int snap_setup_wizard_walk_lists_valid(const snap_walk *walk,
                                              void *resolution,
                                              void *quality)
{
    void *seen[2];
    size_t seen_count = 0;

    if (!walk || !resolution || !quality || walk->overflow ||
        walk->listbox_invalid || walk->listbox_count != 2u)
        return 0;
    for (size_t index = 0; index < walk->target_count; ++index) {
        void *listbox;
        size_t found;

        if (!walk->metadata[index].is_list_row)
            continue;
        listbox = walk->metadata[index].listbox;
        for (found = 0; found < seen_count; ++found) {
            if (seen[found] == listbox)
                break;
        }
        if (found == seen_count && seen_count < 2u)
            seen[seen_count++] = listbox;
    }
    return seen_count == 2u &&
           ((seen[0] == resolution && seen[1] == quality) ||
            (seen[0] == quality && seen[1] == resolution));
}

static int snap_setup_wizard_establish(
    dfu_ui_snap *state, void *window, void *panel,
    const dfu_osk_ui_pointer_contract *contract,
    const dfu_ui_snap_rect *usable, snap_walk *walk, int focus,
    int allow_rebase)
{
    void *listbox = focus == 1 ? state->setup_wizard_quality_listbox
                               : state->setup_wizard_resolution_listbox;
    int32_t selected_index;
    int32_t first_enabled = -1;
    int selected_enabled = 0;
    size_t target_index;

    if (!state || !state->owner || !window || !panel || !contract || !usable ||
        !listbox || !walk || !state->listbox_selected_index_method ||
        (focus != 0 && focus != 1))
        return 0;
    if (!snap_read_i32(state->owner, state->listbox_selected_index_method,
                       listbox, &selected_index))
        return 0;
    if (selected_index < 0 ||
        !snap_listbox_index_enabled(state, listbox, selected_index,
                                    &selected_enabled) ||
        !selected_enabled) {
        if (!allow_rebase)
            return 0;
        if (!snap_listbox_first_enabled_index(state, listbox, &first_enabled) ||
            first_enabled < 0)
            return 0;
        selected_index = first_enabled;
    }
    (void)snap_reveal_list_selection(state, listbox, selected_index);
    memset(walk, 0, sizeof(*walk));
    walk->admit_controls = 1;
    snap_collect_panel(state, panel, usable, 0, walk);
    if (walk->overflow || walk->listbox_invalid ||
        !snap_setup_wizard_walk_lists_valid(
            walk, state->setup_wizard_resolution_listbox,
            state->setup_wizard_quality_listbox) ||
        !snap_standard_list_find_target(walk, listbox, selected_index,
                                        &target_index))
        return 0;
    if (!snap_select_list_target(state, &walk->metadata[target_index]))
        return 0;
    if (!snap_write_cursor(state, contract, &walk->targets[target_index].rect,
                           0))
        return 0;
    snap_clear_selection(state);
    state->active_window = window;
    state->selected_identity = walk->targets[target_index].identity;
    state->selected_listbox = listbox;
    state->selected_list_index = selected_index;
    state->selected_is_list_row = 1;
    state->setup_wizard_focus = focus;
    state->setup_wizard_pointer_owned = 0;
    state->selected_cursor_x = state->live_cursor_x;
    state->selected_cursor_y = state->live_cursor_y;
    snap_enter_list_mode(state);
    (void)snap_clear_list_hover(state,
                                state->setup_wizard_resolution_listbox);
    (void)snap_clear_list_hover(state, state->setup_wizard_quality_listbox);
    return 1;
}

static int snap_setup_wizard_prepare(
    dfu_ui_snap *state, void *window, void *panel,
    const dfu_osk_ui_pointer_contract *contract,
    const dfu_ui_snap_rect *usable, dfu_ui_snap_direction direction,
    snap_walk *walk, int *edge_consumed)
{
    void *listbox = state && state->setup_wizard_focus == 1
                        ? state->setup_wizard_quality_listbox
                        : (state ? state->setup_wizard_resolution_listbox
                                 : NULL);
    int32_t selected_index;
    int32_t target_index;
    size_t target_walk_index;
    int selected_enabled = 0;
    int invalid_origin;
    int ok;

    if (edge_consumed)
        *edge_consumed = 0;
    if (!state || !state->owner || !window || !panel || !contract || !usable ||
        !walk || !edge_consumed || !listbox ||
        (direction != DFU_UI_SNAP_UP && direction != DFU_UI_SNAP_DOWN) ||
        !snap_read_i32(state->owner, state->listbox_selected_index_method,
                       listbox, &selected_index))
        return 0;
    invalid_origin = selected_index < 0 ||
                     !snap_listbox_index_enabled(state, listbox, selected_index,
                                                 &selected_enabled) ||
                     !selected_enabled;
    target_index = selected_index;
    if (invalid_origin) {
        if (direction == DFU_UI_SNAP_DOWN)
            ok = snap_listbox_first_enabled_index(state, listbox, &target_index);
        else
            ok = snap_listbox_last_enabled_index(state, listbox, &target_index);
        if (!ok || target_index < 0) {
            *edge_consumed = 1;
            state->active_window = window;
            snap_exit_list_mode(state);
            snap_clear_selection(state);
            return 1;
        }
    }
    if (!snap_reveal_list_selection(state, listbox, target_index))
        snap_diag_marker(state, "WIZARD_LIST_REVEAL_UNAVAILABLE", NULL);
    memset(walk, 0, sizeof(*walk));
    walk->admit_controls = 1;
    snap_collect_panel(state, panel, usable, 0, walk);
    if (walk->overflow || walk->listbox_invalid ||
        !snap_setup_wizard_walk_lists_valid(
            walk, state->setup_wizard_resolution_listbox,
            state->setup_wizard_quality_listbox) ||
        !snap_standard_list_find_target(walk, listbox, target_index,
                                        &target_walk_index)) {
        *edge_consumed = 1;
        return 1;
    }
    if (state->selected_identity != walk->targets[target_walk_index].identity ||
        state->selected_listbox != listbox ||
        state->selected_list_index != target_index ||
        !state->selected_is_list_row) {
        if (!snap_standard_list_commit_selection(
                state, window, listbox, target_index, walk, contract, usable))
            return 0;
        state->setup_wizard_pointer_owned = 0;
    }
    *edge_consumed = invalid_origin;
    return 1;
}

static int snap_setup_wizard_admit(
    dfu_ui_snap *state, void *window, void *panel,
    const dfu_osk_ui_pointer_contract *contract,
    const dfu_ui_snap_rect *usable, snap_walk *walk,
    int allow_rebase, int reclaim_vertical, void **listbox_out)
{
    void *resolution = NULL;
    void *quality = NULL;
    void *test_button = NULL;
    void *focused = NULL;
    int is_new;
    int reclaimed = 0;
    int32_t owner_index;

    if (listbox_out)
        *listbox_out = NULL;
    if (!state || !state->owner || !window || !panel || !contract || !usable ||
        !walk || !listbox_out || !snap_setup_wizard_window_is(state, window))
        return 0;
    if (!snap_setup_wizard_fetch_objects(state, window, &resolution, &quality,
                                         &test_button)) {
        if (state->list_mode) {
            snap_exit_list_mode(state);
            snap_clear_selection(state);
        }
        snap_setup_wizard_clear_state(state);
        return 0;
    }
    if (!snap_listbox_contract_ready(state, resolution) ||
        !snap_listbox_contract_ready(state, quality) ||
        !snap_setup_wizard_walk_lists_valid(walk, resolution, quality)) {
        /* Stage changed away from Resolution inside the same window object:
         * do not leave the list-mode cursor hidden behind us. */
        if (state->list_mode) {
            snap_exit_list_mode(state);
            snap_clear_selection(state);
        }
        snap_setup_wizard_clear_state(state);
        return 0;
    }
    is_new = state->setup_wizard_window != window;
    if (is_new) {
        snap_exit_list_mode(state);
        snap_clear_selection(state);
        state->active_window = window;
        snap_stop_repeat(state);
    }
    state->setup_wizard_window = window;
    state->setup_wizard_resolution_listbox = resolution;
    state->setup_wizard_quality_listbox = quality;
    state->setup_wizard_test_button = test_button;
    if (is_new)
        state->setup_wizard_focus = -1;
    if (state->setup_wizard_pointer_owned && state->setup_wizard_focus >= 0) {
        if (!reclaim_vertical) {
            *listbox_out = state->setup_wizard_focus == 0 ? resolution
                           : state->setup_wizard_focus == 1 ? quality
                                                            : NULL;
            return 1;
        }
        state->setup_wizard_pointer_owned = 0;
        reclaimed = 1;
    }
    if (state->setup_wizard_focus < 0 || state->setup_wizard_focus > 2) {
        int focus = 0;
        int found = 0;

        for (size_t index = 0; index < walk->target_count; ++index) {
            if (walk->metadata[index].is_list_row &&
                snap_pointer_in_rect(contract, &walk->targets[index].rect)) {
                focus = walk->metadata[index].listbox == quality ? 1 : 0;
                found = 1;
                break;
            }
        }
        if (!found && state->selected_is_list_row &&
            (state->selected_listbox == quality ||
             state->selected_listbox == resolution))
            focus = state->selected_listbox == quality ? 1 : 0;
        state->setup_wizard_focus = focus;
    }
    if (state->setup_wizard_focus == 2) {
        *listbox_out = NULL;
        return 1;
    }
    focused = state->setup_wizard_focus == 1 ? quality : resolution;
    *listbox_out = focused;
    if (!reclaimed && state->selected_is_list_row &&
        state->selected_listbox == focused &&
        snap_read_i32(state->owner, state->listbox_selected_index_method,
                      focused, &owner_index) &&
        owner_index == state->selected_list_index)
        return 1;
    if (!snap_setup_wizard_establish(state, window, panel, contract, usable,
                                     walk, state->setup_wizard_focus,
                                     allow_rebase)) {
        if (state->list_mode) {
            snap_exit_list_mode(state);
            snap_clear_selection(state);
        }
        snap_setup_wizard_clear_state(state);
        *listbox_out = NULL;
        return 0;
    }
    return 1;
}

static int snap_setup_wizard_focus_test(dfu_ui_snap *state, snap_walk *walk,
                                        const dfu_osk_ui_pointer_contract
                                            *contract)
{
    size_t target_index;

    if (!state || !walk || !contract || !state->setup_wizard_test_button)
        return 0;
    for (target_index = 0; target_index < walk->target_count; ++target_index) {
        if (walk->targets[target_index].identity ==
            (uintptr_t)state->setup_wizard_test_button)
            break;
    }
    if (target_index >= walk->target_count)
        return 0;
    snap_exit_list_mode(state);
    snap_clear_selection(state);
    if (!snap_write_cursor(state, contract, &walk->targets[target_index].rect,
                           0))
        return 0;
    state->selected_identity = walk->targets[target_index].identity;
    state->selected_listbox = NULL;
    state->selected_list_index = -1;
    state->selected_is_list_row = 0;
    state->setup_wizard_focus = 2;
    state->setup_wizard_pointer_owned = 0;
    state->selected_cursor_x = state->live_cursor_x;
    state->selected_cursor_y = state->live_cursor_y;
    return 1;
}

static void snap_setup_wizard_observe_window(dfu_ui_snap *state)
{
    dfu_osk_ui_pointer_contract contract;
    dfu_osk_ui_pointer_contract *contract_ptr = &contract;
    dfu_ui_snap_rect usable;
    void *window = NULL;
    void *panel = NULL;
    int active = 0;

    if (!state || !state->setup_wizard_window || !state->owner ||
        !state->controller_mode)
        return;
    if (snap_get_navigation_contract(state, contract_ptr) &&
        snap_active_window(state, contract_ptr, &window, &panel, &usable,
                           &active) &&
        active && window == state->setup_wizard_window) {
        if ((state->setup_wizard_focus == 0 ||
             state->setup_wizard_focus == 1) &&
            state->selected_is_list_row &&
            (fabsf(contract.x - state->selected_cursor_x) > 0.5f ||
             fabsf(contract.y - state->selected_cursor_y) > 0.5f)) {
            state->setup_wizard_pointer_owned = 1;
            state->setup_wizard_focus = -1;
            snap_exit_list_mode(state);
            snap_clear_selection(state);
        }
        return;
    }
    if (state->active_window == state->setup_wizard_window) {
        state->active_window = NULL;
        if (state->selected_listbox ==
                state->setup_wizard_resolution_listbox ||
            state->selected_listbox ==
                state->setup_wizard_quality_listbox) {
            snap_exit_list_mode(state);
            snap_clear_selection(state);
            snap_stop_repeat(state);
        }
    }
    /* The wizard window is no longer topmost: an armed slider edit on it
     * is over (its value was already applied live by the setter). */
    snap_slider_edit_end(state);
    snap_setup_wizard_clear_state(state);
}

/* Location validity for region-view snap, mirroring the owner's
 * checkLocationDiscovered: static MapTable bit, the reveal cheat flag,
 * or the live PlayerGPS dictionary.  The GPS invoke is only reached by
 * the caller for candidates that would otherwise win. */
static int snap_travel_region_discovered(dfu_ui_snap *state,
                                         int32_t pixel_id,
                                         int static_discovered)
{
    unsigned char reveal = 0;
    void *parameters[1];
    void *boxed;
    void *unboxed;
    int ok;

    if (static_discovered)
        return 1;
    if (state->travel_reveal_field &&
        state->owner->api.field_static_get_value) {
        state->owner->api.field_static_get_value(state->travel_reveal_field,
                                                 &reveal);
        if (reveal)
            return 1;
    }
    if (!state->game_manager_instance_method ||
        !state->game_manager_player_gps_method ||
        !state->player_gps_has_discovered_method)
        return 0;
    if (!state->travel_player_gps) {
        void *instance = snap_invoke(state->owner,
                                     state->game_manager_instance_method,
                                     NULL, NULL, &ok);
        void *gps;

        if (!ok || !instance)
            return 0;
        gps = snap_invoke(state->owner,
                          state->game_manager_player_gps_method, instance,
                          NULL, &ok);
        if (!ok || !gps)
            return 0;
        if (state->player_gps_class && state->owner->api.object_get_class &&
            state->owner->api.object_get_class(gps) !=
                state->player_gps_class)
            return 0;
        state->travel_player_gps = gps;
    }
    parameters[0] = &pixel_id;
    boxed = snap_invoke(state->owner, state->player_gps_has_discovered_method,
                        state->travel_player_gps, parameters, &ok);
    if (!ok || !boxed || !state->owner->api.object_unbox)
        return 0;
    unboxed = state->owner->api.object_unbox(boxed);
    if (!unboxed)
        return 0;
    {
        unsigned char discovered = 0;

        memcpy(&discovered, unboxed, sizeof(discovered));
        return discovered != 0;
    }
}

/* Owner filter groups (GetPixelColorIndex): towns include Tavern.
 * Unknown/ship types are never valid targets. */
static int snap_travel_type_filtered(int32_t type, int filter_dungeons,
                                     int filter_temples, int filter_homes,
                                     int filter_towns)
{
    switch (type) {
    case 0: /* TownCity */
    case 1: /* TownHamlet */
    case 2: /* TownVillage */
    case 6: /* Tavern */
        return filter_towns;
    case 3:  /* HomeFarms */
    case 8:  /* HomeWealthy */
    case 11: /* HomePoor */
        return filter_homes;
    case 4:  /* DungeonLabyrinth */
    case 7:  /* DungeonKeep */
    case 10: /* DungeonRuin */
    case 12: /* Graveyard */
    case 13: /* Coven */
        return filter_dungeons;
    case 5: /* ReligionTemple */
    case 9: /* ReligionCult */
        return filter_temples;
    default:
        return 1;
    }
}

static int snap_handle_button_once(dfu_ui_snap *state,
                                   dfu_ui_snap_direction direction, int down)
{
    dfu_osk_ui_pointer_contract contract;
    dfu_ui_snap_rect usable;
    dfu_ui_snap_candidate *chosen;
    snap_walk walk;
    void *window = NULL;
    void *panel = NULL;
    float reference_x;
    float reference_y;
    size_t chosen_index;
    unsigned bit;
    int active;
    int cold_start = 0;
    int pointer_available;
    int surface_width;
    int surface_height;
    int selected_present = 0;
    int character_return_restored = 0;
    int class_active = 0;
    int class_selection_synchronized = 0;
    int inventory_owner_kind = SNAP_INVENTORY_OWNER_NONE;
    int npc_choice_active = 0;
    int npc_choice_selection_synchronized = 0;
    int standard_list_active = 0;
    int standard_list_selection_synchronized = 0;
    int standard_list_edge_consumed = 0;
    int single_list_active = 0;
    int single_list_selection_synchronized = 0;
    int single_list_edge_consumed = 0;
    void *single_list_listbox = NULL;
    int wizard_list_active = 0;
    int wizard_selection_synchronized = 0;
    int wizard_edge_consumed = 0;
    int wizard_admitted = 0;
    void *wizard_listbox = NULL;
    int wizard_column_chosen = 0;
    uintptr_t wizard_column_current = 0;
#if DFU_UI_SNAP_PHASE45_STANDARD_LIST_RUNTIME == 2 || \
    DFU_UI_SNAP_PHASE45_STANDARD_LIST_RUNTIME == 3
    int standard_list_b_result = SNAP_STANDARD_LIST_B_NOT_PICKER;
#endif
    int compare_cursor;
    int list_action;
    int save_list_wrap = 0;
    int forced_list_target = 0;
    void *advanced_listbox = NULL;
    int32_t advanced_list_index = -1;
    int initialize_controller = 0;

    if (!state || direction < DFU_UI_SNAP_UP ||
        direction > DFU_UI_SNAP_RIGHT || !state->owner)
        return 0;
    bit = 1u << (unsigned)direction;
    if (dfu_osk_is_visible(state->owner)) {
        dfu_ui_snap_cancel_modal(state);
        return 0;
    }
    if ((state->owned_dpad_mask & bit) != 0u) {
        if (!down)
            state->owned_dpad_mask &= ~bit;
        return 1;
    }
    /* The controller polling path reports every logical button on every
     * frame.  An unowned release is ordinary gameplay input, not a snap
     * transition; avoid entering the managed reflection path for it. */
    if (!down)
        return 0;
    if (!state->controller_mode)
        return 0;
    /* Automap has an explicit right-stick/shoulder contract in this phase,
     * but D-pad navigation is intentionally not assigned there.  Leave the
     * existing gameplay D-pad mapping untouched and only balance a direction
     * that was already owned before Automap became topmost. */
    snap_automap_observe_window(state);
    if (snap_automap_is_active(state))
        return 0;
    /* Re-assert the verified ListBox row pointer before reading the owner
     * contract.  Persistent Inventory modes never own a synthetic cursor. */
    snap_reapply_live_list_cursor(state);
    pointer_available = dfu_osk_get_ui_pointer_contract(state->owner,
                                                        &contract);
    if (!pointer_available) {
        if (!dfu_osk_get_ui_surface_contract(state->owner, &surface_width,
                                             &surface_height))
            return 0;
        contract.x = (float)surface_width * 0.5f;
        contract.y = (float)surface_height * 0.5f;
        contract.surface_width = surface_width;
        contract.surface_height = surface_height;
        cold_start = 1;
    }
    if (!snap_active_window(state, &contract, &window, &panel, &usable,
                            &active) ||
        !active)
        return 0;
#if DFU_UI_SNAP_PHASE45_STANDARD_LIST_RUNTIME == 2 || \
    DFU_UI_SNAP_PHASE45_STANDARD_LIST_RUNTIME == 3
    /* Candidates B/C are admitted only at this explicit fresh edge. A repeat
     * dispatch is frame polling, so it can never open or re-enter the
     * standard-list adapter. */
    if (!state->repeat_dispatch) {
        standard_list_b_result = snap_standard_list_b_admit(
            state, direction, window, panel, &contract, &usable, 0);
        if (standard_list_b_result == SNAP_STANDARD_LIST_B_NOT_PICKER) {
            snap_phase44_food_list_observe_window(state);
        } else if (standard_list_b_result ==
                   SNAP_STANDARD_LIST_B_FAIL_CLOSED) {
            snap_phase44_food_list_observe_window(state);
            if (state->standard_list_window != window ||
                !state->standard_listbox || state->standard_list_probe_armed) {
                state->standard_list_blocked_mask |=
                    snap_source_dpad_bit(direction);
                return 1;
            }
        }
    } else {
        /* A held FOOD edge remains on the already-qualified path;
         * Candidate B never runs from tick/repeat polling. */
        snap_phase44_food_list_observe_window(state);
    }
#endif
    snap_character_observe_active_window(state, window);
    if (state->talk_window_class && state->owner->api.object_get_class &&
        state->owner->api.object_get_class(window) ==
            state->talk_window_class) {
        if (state->conversation_window != window) {
            state->conversation_window = window;
            state->conversation_left_index_valid = 0;
            state->conversation_controller_selection_valid = 0;
            state->conversation_pointer_owned = 0;
            state->conversation_owned_mask |= state->conversation_level_mask;
        }
    } else {
        state->conversation_window = NULL;
        state->conversation_left_index_valid = 0;
        state->conversation_controller_selection_valid = 0;
        state->conversation_pointer_owned = 0;
    }
    /* Trade shares the inherited tab layout with Inventory but has a
     * different exact owner class and mode-specific action controls.  Observe
     * it here so a synchronous SELL/REPAIR modal transition cannot leave a
     * stale generic selection for the next D-pad edge. */
    snap_trade_observe_window(state);
#if DFU_UI_SNAP_PHASE45_STANDARD_LIST_RUNTIME == 1
    snap_standard_list_observe_window(state);
#elif DFU_UI_SNAP_PHASE45_STANDARD_LIST_RUNTIME == 0
    snap_phase44_food_list_observe_window(state);
#endif
    snap_npc_choice_observe_window(state);
    inventory_owner_kind = snap_inventory_style_kind(state, window);
    if (inventory_owner_kind != SNAP_INVENTORY_OWNER_NONE) {
        if (state->inventory_window != window ||
            state->inventory_owner_kind != inventory_owner_kind)
            state->inventory_owned_mask |= state->inventory_level_mask;
        state->inventory_window = window;
        state->inventory_owner_kind = inventory_owner_kind;
        /* A D-pad edge explicitly reclaims controller ownership after a
         * pointer move, while retaining the generic Button identity as the
         * directional reference when one exists. */
        state->inventory_pointer_owned = 0;
        snap_inventory_forget_selection(state);
    } else {
        state->inventory_window = NULL;
        state->inventory_owner_kind = SNAP_INVENTORY_OWNER_NONE;
        snap_inventory_forget_selection(state);
    }
    if (state->class_select_window_class && state->owner->api.object_get_class &&
        state->owner->api.object_get_class(window) ==
            state->class_select_window_class) {
        class_active = 1;
        if (state->class_window != window) {
            state->class_window = window;
            state->class_a_armed = 0;
            snap_stop_repeat(state);
        }
        /* A new D-pad edge explicitly reclaims the exact class-list owner
         * after pointer/analog handoff. */
        state->class_pointer_owned = 0;
    } else if (state->class_window) {
        if (state->active_window == state->class_window) {
            snap_exit_list_mode(state);
            snap_clear_selection(state);
            state->active_window = NULL;
            snap_stop_repeat(state);
        }
        state->class_window = NULL;
        state->class_pointer_owned = 0;
        state->class_a_armed = 0;
    }
    if (state->owner->api.object_get_class) {
        void *active_class = state->owner->api.object_get_class(window);

        npc_choice_active = snap_npc_choice_owner_index(state, active_class) !=
                            DFU_UI_SNAP_NPC_CHOICE_NONE &&
                            state->npc_choice_window == window;
        standard_list_active = state->standard_list_window == window &&
                               state->standard_listbox != NULL;
#if DFU_UI_SNAP_PHASE45_STANDARD_LIST_RUNTIME == 2 || \
    DFU_UI_SNAP_PHASE45_STANDARD_LIST_RUNTIME == 3
        standard_list_active = state->standard_list_probe_armed &&
                               standard_list_active;
#endif
#if DFU_UI_SNAP_PHASE45_STANDARD_LIST_RUNTIME == 1
        if (active_class == state->list_picker_window_class &&
            !standard_list_active) {
            /* The exact base picker is a known owner boundary, but its live
             * ListBox contract is not admissible right now (missing field,
             * rebuild, malformed geometry, or multiple active lists).  Do
             * not let the generic geometry walker turn that unknown owner
             * into a false Button navigation surface. */
            state->owned_dpad_mask |= bit;
            snap_diag(state, "navigate", direction, 0,
                      "standard-list-contract-unavailable");
            return 1;
        }
#endif
    }
    memset(&walk, 0, sizeof(walk));
    walk.admit_controls = snap_wizard_controls_window_is(state, window);
    snap_collect_panel(state, panel, &usable, 0, &walk);
    if (!dfu_ui_snap_should_consume_dpad(0, 1, 0))
        return 0;
#if DFU_UI_SNAP_PHASE45_STANDARD_LIST_RUNTIME == 1 || \
    DFU_UI_SNAP_PHASE45_STANDARD_LIST_RUNTIME == 2 || \
    DFU_UI_SNAP_PHASE45_STANDARD_LIST_RUNTIME == 3
    if (standard_list_active &&
        !snap_standard_list_walk_valid(&walk, state->standard_listbox)) {
        snap_exit_list_mode(state);
        snap_clear_selection(state);
        state->owned_dpad_mask |= bit;
#if DFU_UI_SNAP_PHASE45_STANDARD_LIST_RUNTIME == 2 || \
    DFU_UI_SNAP_PHASE45_STANDARD_LIST_RUNTIME == 3
        snap_standard_list_b_marker(state, direction, "NAVIGATION_FAIL",
                                    "tree-rebuild");
#endif
        snap_diag(state, "navigate", direction, walk.target_count,
                  "standard-list-rebuild-unavailable");
        return 1;
    }
    if (standard_list_active && walk.target_count == 0) {
        /* Empty/all-disabled standard lists are safe no-ops for every D-pad
         * direction.  Keep the edge inside the modal owner instead of
         * leaking it to gameplay. */
        snap_exit_list_mode(state);
        snap_clear_selection(state);
        state->owned_dpad_mask |= bit;
#if DFU_UI_SNAP_PHASE45_STANDARD_LIST_RUNTIME == 2 || \
    DFU_UI_SNAP_PHASE45_STANDARD_LIST_RUNTIME == 3
        snap_standard_list_b_marker(state, direction, "NAVIGATION_OK",
                                    "empty");
#endif
        snap_diag(state, "navigate", direction, 0,
                  "standard-list-empty");
        return 1;
    }
#endif
    if (!standard_list_active) {
        wizard_admitted = snap_setup_wizard_admit(
            state, window, panel, &contract, &usable, &walk, 1,
            direction == DFU_UI_SNAP_UP || direction == DFU_UI_SNAP_DOWN,
            &wizard_listbox);
        if (wizard_admitted &&
            (state->setup_wizard_focus == 0 ||
             state->setup_wizard_focus == 1) &&
            state->selected_is_list_row &&
            state->selected_listbox == wizard_listbox)
            wizard_list_active = 1;
    }
    /* A window whose live panel exposes exactly one ListBox, and which has no
     * dedicated owner arbitration, is list-first.  Adopting the owner
     * SelectedIndex row here (from the walk this edge already collected) is
     * what stops the first UP/DOWN from choosing the Button below the list.
     * The routing flag is only set while the list itself owns the selection,
     * so a deliberate horizontal move to an owner Button is preserved. */
    if (!standard_list_active &&
        snap_single_list_admit(state, window, panel, &contract, &usable, &walk,
                               1,
                               direction == DFU_UI_SNAP_UP ||
                               direction == DFU_UI_SNAP_DOWN,
                               &single_list_listbox))
        single_list_active = state->selected_is_list_row &&
                             state->selected_listbox == single_list_listbox;
    if (state->active_window != window) {
        state->active_window = window;
        snap_exit_list_mode(state);
        snap_stop_repeat(state);
        snap_clear_selection(state);
    }
    if (npc_choice_active && !state->npc_choice_pointer_owned &&
        state->selected_identity != 0) {
        /* Fresh NPC menus are synchronized to talkButton by the exact owner
         * observer.  Do not let the stale pre-entry pointer or the fallback
         * surface center replace that logical TALK origin. */
        npc_choice_selection_synchronized = 1;
        cold_start = 0;
        selected_present = 1;
        contract.x = state->selected_cursor_x;
        contract.y = state->selected_cursor_y;
    }
    if (standard_list_active &&
        (direction == DFU_UI_SNAP_UP || direction == DFU_UI_SNAP_DOWN)) {
#if DFU_UI_SNAP_PHASE45_STANDARD_LIST_RUNTIME == 2 || \
    DFU_UI_SNAP_PHASE45_STANDARD_LIST_RUNTIME == 3
        snap_standard_list_b_marker(state, direction, "NAVIGATION_BEGIN",
                                    "begin");
#endif
#if DFU_UI_SNAP_PHASE45_STANDARD_LIST_RUNTIME == 1 || \
    DFU_UI_SNAP_PHASE45_STANDARD_LIST_RUNTIME == 2 || \
    DFU_UI_SNAP_PHASE45_STANDARD_LIST_RUNTIME == 3
        state->standard_list_needs_direction = 0;
        if (!snap_standard_list_prepare_selection(
                state, window, panel, &contract, &usable, direction, &walk,
                &standard_list_edge_consumed)) {
            state->owned_dpad_mask |= bit;
#if DFU_UI_SNAP_PHASE45_STANDARD_LIST_RUNTIME == 2 || \
    DFU_UI_SNAP_PHASE45_STANDARD_LIST_RUNTIME == 3
            snap_standard_list_b_marker(state, direction, "NAVIGATION_FAIL",
                                        "fail");
#endif
            snap_diag(state, "navigate", direction, walk.target_count,
                      "standard-list-selection-sync-failed");
            return 1;
        }
        if (standard_list_edge_consumed) {
            state->owned_dpad_mask |= bit;
#if DFU_UI_SNAP_PHASE45_STANDARD_LIST_RUNTIME == 2 || \
    DFU_UI_SNAP_PHASE45_STANDARD_LIST_RUNTIME == 3
            snap_standard_list_b_marker(state, direction, "NAVIGATION_OK",
                                        "origin");
#endif
            snap_diag(state, "navigate", direction, walk.target_count,
                      "standard-list-origin");
            return 1;
        }
        cold_start = 0;
        selected_present = 1;
        if (state->selected_identity != 0) {
            /* The preparation path may have just written the owner-selected
             * row and cursor.  Keep the local contract in step with that
             * authoritative handoff so the stale pre-entry pointer cannot
             * clear the fresh standard-list selection before directional
             * navigation. */
            standard_list_selection_synchronized = 1;
            contract.x = state->selected_cursor_x;
            contract.y = state->selected_cursor_y;
        }
#else
        if (!snap_phase44_food_list_prepare_selection(
                state, window, panel, &contract, &usable, direction, &walk,
                &standard_list_edge_consumed)) {
            state->owned_dpad_mask |= bit;
            snap_diag(state, "navigate", direction, walk.target_count,
                      "food-list-selection-sync-failed");
            return 1;
        }
        if (standard_list_edge_consumed) {
            state->owned_dpad_mask |= bit;
            snap_diag(state, "navigate", direction, walk.target_count,
                      "food-list-origin");
            return 1;
        }
        cold_start = 0;
        selected_present = 1;
        if (state->selected_identity != 0) {
            standard_list_selection_synchronized = 1;
            contract.x = state->selected_cursor_x;
            contract.y = state->selected_cursor_y;
        }
#endif
    }
    if (wizard_list_active &&
        (direction == DFU_UI_SNAP_UP || direction == DFU_UI_SNAP_DOWN)) {
        state->setup_wizard_pointer_owned = 0;
        if (!snap_setup_wizard_prepare(
                state, window, panel, &contract, &usable, direction, &walk,
                &wizard_edge_consumed)) {
            state->owned_dpad_mask |= bit;
            snap_diag(state, "navigate", direction, walk.target_count,
                      "wizard-list-selection-sync-failed");
            return 1;
        }
        if (wizard_edge_consumed) {
            state->owned_dpad_mask |= bit;
            snap_diag(state, "navigate", direction, walk.target_count,
                      "wizard-list-origin");
            return 1;
        }
        cold_start = 0;
        selected_present = 1;
        if (state->selected_identity != 0) {
            wizard_selection_synchronized = 1;
            contract.x = state->selected_cursor_x;
            contract.y = state->selected_cursor_y;
        }
    }
    if (single_list_active &&
        (direction == DFU_UI_SNAP_UP || direction == DFU_UI_SNAP_DOWN)) {
        /* A fresh D-pad edge explicitly reclaims the list after the analog
         * handoff.  The origin row is the owner SelectedIndex, not the flat
         * geometry neighbour below the list. */
        state->single_list_pointer_owned = 0;
        if (!snap_single_list_prepare_selection(
                state, window, panel, &contract, &usable, direction, &walk,
                &single_list_edge_consumed)) {
            state->owned_dpad_mask |= bit;
            snap_diag(state, "navigate", direction, walk.target_count,
                      "single-list-selection-sync-failed");
            return 1;
        }
        if (single_list_edge_consumed) {
            state->owned_dpad_mask |= bit;
            snap_diag(state, "navigate", direction, walk.target_count,
                      "single-list-origin");
            return 1;
        }
        cold_start = 0;
        selected_present = 1;
        if (state->selected_identity != 0) {
            single_list_selection_synchronized = 1;
            contract.x = state->selected_cursor_x;
            contract.y = state->selected_cursor_y;
        }
    }
    if (class_active &&
        (direction == DFU_UI_SNAP_UP || direction == DFU_UI_SNAP_DOWN)) {
        if (!snap_synchronize_class_selection(state, window, panel, &usable,
                                              &walk)) {
            state->owned_dpad_mask |= bit;
            snap_diag(state, "navigate", direction, walk.target_count,
                      "class-selection-sync-failed");
            return 1;
        }
        /* Synchronization establishes only semantic owner selection.  Apply
         * this edge through SelectPrevious/SelectNext below without changing
         * either pointer position or controllerCursorPosition. */
        cold_start = 0;
        selected_present = 1;
        class_selection_synchronized = 1;
    }
    if (!state->slider_edit_active &&
        snap_wizard_controls_window_is(state, window))
        snap_strip_wizard_focus_wash(state, &walk);
    /* Race select is a full-map click surface with no Button/ListBox
     * targets (irregular province regions on the 320x200 picker bitmap):
     * DPad snaps the cursor between race representative pixels (the
     * in-region pixel closest to each region centroid in the exact
     * owner TAMRIEL2.IMG), and A clicks the snapped position through
     * the ordinary activation path.  The cursor is otherwise the left
     * stick there; a plain pixel step remains only as a fallback when
     * the panel geometry conversion is unavailable. */
    if (state->race_select_window_class && state->owner->api.object_get_class &&
        state->owner->api.object_get_class(window) ==
            state->race_select_window_class) {
        static const struct {
            int32_t id;
            float x;
            float y;
        } race_points[] = {
            { 1, 75.0f, 55.0f },   /* Breton */
            { 2, 97.0f, 84.0f },   /* Redguard */
            { 3, 157.0f, 54.0f },  /* Nord */
            { 4, 242.0f, 75.0f },  /* DarkElf */
            { 5, 63.0f, 158.0f },  /* HighElf */
            { 6, 130.0f, 146.0f }, /* WoodElf */
            { 7, 169.0f, 144.0f }, /* Khajiit */
            { 8, 237.0f, 151.0f }, /* Argonian */
        };
        dfu_ui_snap_rect panel_rect;
        snap_vector2 panel_size;
        void *native_panel = NULL;

        /* The click surface is the NativePanel (first ParentPanel
         * component of exact class Panel), not the full-screen
         * ParentPanel snap_active_window returns. */
        if (panel && state->panel_components_method &&
            state->collection_count_method && state->collection_item_method &&
            state->panel_class && state->owner->api.object_get_class) {
            void *components;
            void *boxed_count;
            int ok;
            int32_t count = 0;

            components = snap_invoke(state->owner,
                                     state->panel_components_method, panel,
                                     NULL, &ok);
            if (ok && components) {
                boxed_count = snap_invoke(state->owner,
                                          state->collection_count_method,
                                          components, NULL, &ok);
                if (ok && boxed_count && state->owner->api.object_unbox) {
                    void *unboxed_count =
                        state->owner->api.object_unbox(boxed_count);

                    if (unboxed_count) {
                        memcpy(&count, unboxed_count, sizeof(count));
                        for (int32_t component_index = 0;
                             component_index < count; ++component_index) {
                            void *parameters[1] = { &component_index };
                            void *candidate = snap_invoke(
                                state->owner, state->collection_item_method,
                                components, parameters, &ok);

                            if (!ok || !candidate)
                                break;
                            if (state->owner->api.object_get_class(
                                    candidate) == state->panel_class) {
                                native_panel = candidate;
                                break;
                            }
                        }
                    }
                }
            }
        }

        if (native_panel && state->component_rectangle_method &&
            state->component_size_method &&
            snap_read_rect(state->owner, state->component_rectangle_method,
                           native_panel, &panel_rect) &&
            snap_read_vector2(state->owner, state->component_size_method,
                              native_panel, &panel_size) &&
            panel_size.x > 0.0f && panel_size.y > 0.0f &&
            panel_rect.width > 0.0f && panel_rect.height > 0.0f &&
            contract.surface_width > 0 && contract.surface_height > 0) {
            const float scale_x = panel_rect.width / panel_size.x;
            const float scale_y = panel_rect.height / panel_size.y;
            const float cursor_top_y =
                (float)contract.surface_height - contract.y;
            float origin_x;
            float origin_y;
            int32_t exclude_id = 0;
            int chosen_index = -1;
            float chosen_score = 0.0f;
            size_t index;

            if (state->race_select_parked_valid &&
                state->race_select_current_id > 0 &&
                fabsf(contract.x - state->race_select_parked_x) <= 2.0f &&
                fabsf(cursor_top_y - state->race_select_parked_y) <= 2.0f) {
                const void *current = NULL;

                for (index = 0;
                     index < sizeof(race_points) / sizeof(race_points[0]);
                     ++index) {
                    if (race_points[index].id ==
                        state->race_select_current_id) {
                        current = &race_points[index];
                        break;
                    }
                }
                if (current) {
                    origin_x = race_points[index].x;
                    origin_y = race_points[index].y;
                    exclude_id = state->race_select_current_id;
                } else {
                    origin_x = (contract.x - panel_rect.x) / scale_x;
                    origin_y = (cursor_top_y - panel_rect.y) / scale_y;
                }
            } else {
                origin_x = (contract.x - panel_rect.x) / scale_x;
                origin_y = (cursor_top_y - panel_rect.y) / scale_y;
            }
            if (cold_start || !pointer_available) {
                origin_x = panel_size.x * 0.5f;
                origin_y = panel_size.y * 0.5f;
                exclude_id = 0;
            }
            for (index = 0; index < sizeof(race_points) / sizeof(race_points[0]);
                 ++index) {
                float dx = race_points[index].x - origin_x;
                float dy = race_points[index].y - origin_y;
                float score;
                int ahead;

                if (race_points[index].id == exclude_id)
                    continue;
                switch (direction) {
                case DFU_UI_SNAP_RIGHT:
                    ahead = dx > 0.0f;
                    score = dx + fabsf(dy) * 2.0f;
                    break;
                case DFU_UI_SNAP_LEFT:
                    ahead = dx < 0.0f;
                    score = -dx + fabsf(dy) * 2.0f;
                    break;
                case DFU_UI_SNAP_DOWN:
                    ahead = dy > 0.0f;
                    score = dy + fabsf(dx) * 2.0f;
                    break;
                default:
                    ahead = dy < 0.0f;
                    score = -dy + fabsf(dx) * 2.0f;
                    break;
                }
                if (!ahead)
                    continue;
                if (chosen_index < 0 || score < chosen_score) {
                    chosen_index = (int)index;
                    chosen_score = score;
                }
            }
            state->owned_dpad_mask |= bit;
            if (chosen_index < 0) {
                snap_diag(state, "navigate", direction, walk.target_count,
                          "race-select-no-neighbor");
                return 1;
            }
            {
                float screen_x = panel_rect.x +
                                 (race_points[chosen_index].x + 0.5f) * scale_x;
                float screen_y = panel_rect.y +
                                 (race_points[chosen_index].y + 0.5f) * scale_y;
                dfu_ui_snap_rect point;

                if (screen_x < usable.x)
                    screen_x = usable.x;
                if (screen_x > usable.x + usable.width - 1.0f)
                    screen_x = usable.x + usable.width - 1.0f;
                if (screen_y < usable.y)
                    screen_y = usable.y;
                if (screen_y > usable.y + usable.height - 1.0f)
                    screen_y = usable.y + usable.height - 1.0f;
                point.x = screen_x - 1.0f;
                point.y = screen_y - 1.0f;
                point.width = 2.0f;
                point.height = 2.0f;
                if (!snap_write_cursor(state, &contract, &point,
                                       cold_start)) {
                    snap_diag(state, "navigate", direction,
                              walk.target_count, "race-select-step-failed");
                    return 1;
                }
                state->race_select_current_id = race_points[chosen_index].id;
                state->race_select_parked_x = screen_x;
                state->race_select_parked_y = screen_y;
                state->race_select_parked_valid = 1;
                state->selected_cursor_x = state->live_cursor_x;
                state->selected_cursor_y = state->live_cursor_y;
                snap_diag_marker(state, "RACE_SELECT_SNAP", NULL);
                return 1;
            }
        }
        const float step = 10.0f;
        float cursor_x = contract.x;
        float cursor_y = (float)contract.surface_height - contract.y;
        dfu_ui_snap_rect point;

        if (contract.surface_width <= 0 || contract.surface_height <= 0)
            return 0;
        if (direction == DFU_UI_SNAP_LEFT)
            cursor_x -= step;
        else if (direction == DFU_UI_SNAP_RIGHT)
            cursor_x += step;
        else if (direction == DFU_UI_SNAP_UP)
            cursor_y -= step;
        else
            cursor_y += step;
        if (cursor_x < usable.x)
            cursor_x = usable.x;
        if (cursor_x > usable.x + usable.width - 1.0f)
            cursor_x = usable.x + usable.width - 1.0f;
        if (cursor_y < usable.y)
            cursor_y = usable.y;
        if (cursor_y > usable.y + usable.height - 1.0f)
            cursor_y = usable.y + usable.height - 1.0f;
        point.x = cursor_x - 1.0f;
        point.y = cursor_y - 1.0f;
        point.width = 2.0f;
        point.height = 2.0f;
        state->owned_dpad_mask |= bit;
        if (!snap_write_cursor(state, &contract, &point, cold_start)) {
            snap_diag(state, "navigate", direction, walk.target_count,
                      "race-select-step-failed");
            return 1;
        }
        state->selected_cursor_x = state->live_cursor_x;
        state->selected_cursor_y = state->live_cursor_y;
        snap_diag(state, "navigate", direction, walk.target_count,
                  "race-select-step");
        return 1;
    }
    /* World-map region snap: in the unselected world view the map is a
     * pixel region-picker surface (TRAV0I01.IMG, region = byte-128).
     * DPad snaps the cursor between region representative pixels (the
     * in-band pixel closest to each region centroid), exactly like
     * race select; A opens the region through ordinary activation.
     * Region view (locations) and zoom keep the generic walk. */
    if (state->travel_map_window_class && state->owner->api.object_get_class &&
        state->owner->api.object_get_class(window) ==
            state->travel_map_window_class) {
        static const struct {
            int32_t id;
            float x;
            float y;
        } travel_points[] = {
            { 0, 135.0f, 154.0f }, { 1, 252.0f, 144.0f },
            { 5, 170.0f, 34.0f },  { 9, 223.0f, 77.0f },
            { 11, 193.0f, 163.0f }, { 16, 272.0f, 36.0f },
            { 17, 64.0f, 70.0f },  { 18, 57.0f, 48.0f },
            { 19, 38.0f, 96.0f },  { 20, 122.0f, 135.0f },
            { 21, 131.0f, 60.0f }, { 22, 228.0f, 107.0f },
            { 23, 290.0f, 84.0f }, { 26, 280.0f, 63.0f },
            { 32, 69.0f, 24.0f },  { 33, 263.0f, 69.0f },
            { 34, 231.0f, 50.0f }, { 35, 217.0f, 38.0f },
            { 36, 192.0f, 48.0f }, { 37, 194.0f, 34.0f },
            { 38, 165.0f, 16.0f }, { 39, 146.0f, 40.0f },
            { 40, 114.0f, 19.0f }, { 41, 121.0f, 37.0f },
            { 42, 99.0f, 58.0f },  { 43, 58.0f, 165.0f },
            { 44, 70.0f, 155.0f }, { 45, 79.0f, 144.0f },
            { 46, 92.0f, 147.0f }, { 47, 156.0f, 134.0f },
            { 48, 175.0f, 120.0f }, { 49, 229.0f, 117.0f },
            { 50, 262.0f, 107.0f }, { 51, 268.0f, 124.0f },
            { 52, 302.0f, 115.0f }, { 53, 278.0f, 154.0f },
            { 54, 208.0f, 148.0f }, { 55, 147.0f, 151.0f },
            { 56, 135.0f, 160.0f }, { 57, 314.0f, 85.0f },
            { 58, 30.0f, 53.0f },  { 59, 35.0f, 38.0f },
            { 60, 87.0f, 39.0f },  { 61, 138.0f, 121.0f },
        };
        dfu_ui_snap_rect panel_rect;
        snap_vector2 panel_size;
        void *native_panel = snap_find_native_panel(state, panel);

        snap_travel_map_observe_window(state);
        if (state->travel_map_window == window &&
            state->travel_map_selected_region < 0 &&
            !state->travel_map_zoomed) {
            if (native_panel && state->component_rectangle_method &&
                state->component_size_method &&
                snap_read_rect(state->owner,
                               state->component_rectangle_method,
                               native_panel, &panel_rect) &&
                snap_read_vector2(state->owner,
                                  state->component_size_method,
                                  native_panel, &panel_size) &&
                panel_size.x > 0.0f && panel_size.y > 0.0f &&
                panel_rect.width > 0.0f && panel_rect.height > 0.0f &&
                contract.surface_width > 0 &&
                contract.surface_height > 0) {
                const float scale_x = panel_rect.width / panel_size.x;
                const float scale_y = panel_rect.height / panel_size.y;
                const float cursor_top_y =
                    (float)contract.surface_height - contract.y;
                float origin_x;
                float origin_y;
                int32_t exclude_id = -1;
                int chosen_index = -1;
                float chosen_score = 0.0f;
                size_t index;

                if (state->travel_map_parked_valid &&
                    state->travel_map_current_region >= 0 &&
                    fabsf(contract.x - state->travel_map_parked_x) <= 2.0f &&
                    fabsf(cursor_top_y - state->travel_map_parked_y) <=
                        2.0f) {
                    const void *current = NULL;

                    for (index = 0;
                         index < sizeof(travel_points) /
                                     sizeof(travel_points[0]);
                         ++index) {
                        if (travel_points[index].id ==
                            state->travel_map_current_region) {
                            current = &travel_points[index];
                            break;
                        }
                    }
                    if (current) {
                        origin_x = travel_points[index].x;
                        origin_y = travel_points[index].y;
                        exclude_id = state->travel_map_current_region;
                    } else {
                        origin_x = (contract.x - panel_rect.x) / scale_x;
                        origin_y = (cursor_top_y - panel_rect.y) / scale_y;
                    }
                } else {
                    origin_x = (contract.x - panel_rect.x) / scale_x;
                    origin_y = (cursor_top_y - panel_rect.y) / scale_y;
                }
                if (cold_start || !pointer_available) {
                    origin_x = panel_size.x * 0.5f;
                    origin_y = panel_size.y * 0.5f;
                    exclude_id = -1;
                }
                for (index = 0;
                     index < sizeof(travel_points) / sizeof(travel_points[0]);
                     ++index) {
                    float dx = travel_points[index].x - origin_x;
                    float dy = travel_points[index].y - origin_y;
                    float score;
                    int ahead;

                    if (travel_points[index].id == exclude_id)
                        continue;
                    switch (direction) {
                    case DFU_UI_SNAP_RIGHT:
                        ahead = dx > 0.0f;
                        score = dx + fabsf(dy) * 2.0f;
                        break;
                    case DFU_UI_SNAP_LEFT:
                        ahead = dx < 0.0f;
                        score = -dx + fabsf(dy) * 2.0f;
                        break;
                    case DFU_UI_SNAP_DOWN:
                        ahead = dy > 0.0f;
                        score = dy + fabsf(dx) * 2.0f;
                        break;
                    default:
                        ahead = dy < 0.0f;
                        score = -dy + fabsf(dx) * 2.0f;
                        break;
                    }
                    if (!ahead)
                        continue;
                    if (chosen_index < 0 || score < chosen_score) {
                        chosen_index = (int)index;
                        chosen_score = score;
                    }
                }
                state->owned_dpad_mask |= bit;
                if (chosen_index < 0) {
                    snap_diag(state, "navigate", direction,
                              walk.target_count,
                              "travel-select-no-neighbor");
                    return 1;
                }
                {
                    float screen_x =
                        panel_rect.x +
                        (travel_points[chosen_index].x + 0.5f) * scale_x;
                    float screen_y =
                        panel_rect.y +
                        (travel_points[chosen_index].y + 0.5f) * scale_y;
                    dfu_ui_snap_rect point;

                    if (screen_x < usable.x)
                        screen_x = usable.x;
                    if (screen_x > usable.x + usable.width - 1.0f)
                        screen_x = usable.x + usable.width - 1.0f;
                    if (screen_y < usable.y)
                        screen_y = usable.y;
                    if (screen_y > usable.y + usable.height - 1.0f)
                        screen_y = usable.y + usable.height - 1.0f;
                    point.x = screen_x - 1.0f;
                    point.y = screen_y - 1.0f;
                    point.width = 2.0f;
                    point.height = 2.0f;
                    if (!snap_write_cursor(state, &contract, &point,
                                           cold_start)) {
                        snap_diag(state, "navigate", direction,
                                  walk.target_count,
                                  "travel-select-step-failed");
                        return 1;
                    }
                    state->travel_map_current_region =
                        travel_points[chosen_index].id;
                    state->travel_map_parked_x = screen_x;
                    state->travel_map_parked_y = screen_y;
                    state->travel_map_parked_valid = 1;
                    state->selected_cursor_x = state->live_cursor_x;
                    state->selected_cursor_y = state->live_cursor_y;
                    snap_diag_marker(state, "TRAVEL_SELECT_SNAP", NULL);
                    return 1;
                }
            }
            {
                const float step = 10.0f;
                float cursor_x = contract.x;
                float cursor_y = (float)contract.surface_height - contract.y;
                dfu_ui_snap_rect point;

                if (contract.surface_width <= 0 ||
                    contract.surface_height <= 0)
                    return 0;
                if (direction == DFU_UI_SNAP_LEFT)
                    cursor_x -= step;
                else if (direction == DFU_UI_SNAP_RIGHT)
                    cursor_x += step;
                else if (direction == DFU_UI_SNAP_UP)
                    cursor_y -= step;
                else
                    cursor_y += step;
                if (cursor_x < usable.x)
                    cursor_x = usable.x;
                if (cursor_x > usable.x + usable.width - 1.0f)
                    cursor_x = usable.x + usable.width - 1.0f;
                if (cursor_y < usable.y)
                    cursor_y = usable.y;
                if (cursor_y > usable.y + usable.height - 1.0f)
                    cursor_y = usable.y + usable.height - 1.0f;
                point.x = cursor_x - 1.0f;
                point.y = cursor_y - 1.0f;
                point.width = 2.0f;
                point.height = 2.0f;
                state->owned_dpad_mask |= bit;
                if (!snap_write_cursor(state, &contract, &point,
                                       cold_start)) {
                    snap_diag(state, "navigate", direction,
                              walk.target_count,
                              "travel-select-step-failed");
                    return 1;
                }
                state->selected_cursor_x = state->live_cursor_x;
                state->selected_cursor_y = state->live_cursor_y;
                snap_diag(state, "navigate", direction, walk.target_count,
                          "travel-select-step");
                return 1;
            }
        } else if (state->travel_map_window == window &&
                   state->travel_map_selected_region >= 0) {
            /* Region view: DPad snaps between location dots.  The
             * cursor starts from its current map position (nearest
             * valid dot in the pressed direction); A then travels via
             * the ordinary activation path.  Geometry and validity
             * mirror the owner picking path (see generated table). */
            int filter_dungeons = 0;
            int filter_temples = 0;
            int filter_homes = 0;
            int filter_towns = 0;
            int identifying = 0;
            int finding = 0;
            snap_vector2 zoom_offset;
            int32_t zoomfactor = 0;
            int zoom_ok = !state->travel_map_zoomed;

            memset(&zoom_offset, 0, sizeof(zoom_offset));
            if (state->travel_map_zoomed &&
                state->travel_zoom_offset_field &&
                state->travel_zoomfactor_field &&
                snap_read_vector2_field(state->owner, window,
                                        state->travel_zoom_offset_field,
                                        &zoom_offset) &&
                snap_read_i32_field(state->owner, window,
                                    state->travel_zoomfactor_field,
                                    &zoomfactor) &&
                zoomfactor == 2 && zoom_offset.x >= 0.0f &&
                zoom_offset.x <= 160.0f && zoom_offset.y >= 0.0f &&
                zoom_offset.y <= 80.0f)
                zoom_ok = 1;

            if (zoom_ok && state->travel_filter_dungeons_field &&
                state->travel_filter_temples_field &&
                state->travel_filter_homes_field &&
                state->travel_filter_towns_field &&
                state->travel_identifying_field &&
                state->travel_finding_location_field &&
                snap_read_bool_field(state->owner, window,
                                     state->travel_filter_dungeons_field,
                                     &filter_dungeons) &&
                snap_read_bool_field(state->owner, window,
                                     state->travel_filter_temples_field,
                                     &filter_temples) &&
                snap_read_bool_field(state->owner, window,
                                     state->travel_filter_homes_field,
                                     &filter_homes) &&
                snap_read_bool_field(state->owner, window,
                                     state->travel_filter_towns_field,
                                     &filter_towns) &&
                snap_read_bool_field(state->owner, window,
                                     state->travel_identifying_field,
                                     &identifying) &&
                snap_read_bool_field(state->owner, window,
                                     state->travel_finding_location_field,
                                     &finding) &&
                !(identifying && finding) && native_panel &&
                state->component_rectangle_method &&
                state->component_size_method &&
                snap_read_rect(state->owner,
                               state->component_rectangle_method,
                               native_panel, &panel_rect) &&
                snap_read_vector2(state->owner,
                                  state->component_size_method,
                                  native_panel, &panel_size) &&
                panel_size.x > 0.0f && panel_size.y > 0.0f &&
                panel_rect.width > 0.0f && panel_rect.height > 0.0f &&
                contract.surface_width > 0 &&
                contract.surface_height > 0) {
                const int32_t region = state->travel_map_selected_region;
                const int32_t map_index = state->travel_map_index;
                const float scale_x = panel_rect.width / panel_size.x;
                const float scale_y = panel_rect.height / panel_size.y;
                const float cursor_top_y =
                    (float)contract.surface_height - contract.y;
                float origin_x = 160.0f;
                float origin_y = 80.0f;
                int32_t exclude_pixel = -1;
                int parked_origin = 0;
                int act = 0;
                int have_origin = 0;
                int32_t origin_x32 = 0;
                int32_t origin_y32 = 0;
                size_t origin_index;

                for (origin_index = 0;
                     origin_index <
                         sizeof(dfu_travel_origins) /
                             sizeof(dfu_travel_origins[0]);
                     ++origin_index) {
                    if (dfu_travel_origins[origin_index].region == region &&
                        dfu_travel_origins[origin_index].map_index ==
                            map_index) {
                        origin_x32 = dfu_travel_origins[origin_index].ox;
                        origin_y32 = dfu_travel_origins[origin_index].oy;
                        have_origin = 1;
                        break;
                    }
                }
                if (have_origin) {
                    float cursor_bx =
                        (contract.x - panel_rect.x) / scale_x;
                    float cursor_by =
                        (cursor_top_y - panel_rect.y) / scale_y;

                    if (state->travel_region_parked_valid &&
                        state->travel_region_parked_region == region &&
                        state->travel_region_parked_map_index == map_index &&
                        state->travel_region_parked_zoomed ==
                            state->travel_map_zoomed &&
                        (!state->travel_map_zoomed ||
                         (state->travel_region_parked_zoom_x ==
                              zoom_offset.x &&
                          state->travel_region_parked_zoom_y ==
                              zoom_offset.y)) &&
                        state->travel_region_current_pixel_id >= 0 &&
                        fabsf(contract.x - state->travel_region_parked_x) <=
                            2.0f &&
                        fabsf(cursor_top_y -
                              state->travel_region_parked_y) <= 2.0f) {
                        int32_t pmx =
                            state->travel_region_current_pixel_id % 1000;
                        int32_t pmy =
                            state->travel_region_current_pixel_id / 1000;
                        float repr_x;
                        float repr_y;

                        if (region == 19) {
                            repr_x = (float)((pmx - 60) * 4 + 2);
                            repr_y = (float)((pmy - 212) * 4 + 2);
                        } else if (region == 61) {
                            repr_x = (float)(440 + (pmx - 440) * 4 +
                                             (pmx >= 440 ? 2 : -2));
                            repr_y = (float)(340 + (pmy - 340) * 4 +
                                             (pmy >= 340 ? 2 : -2));
                        } else {
                            repr_x = (float)pmx;
                            repr_y = (float)pmy;
                        }
                        origin_x = repr_x - (float)origin_x32;
                        origin_y = repr_y - (float)origin_y32;
                        exclude_pixel =
                            state->travel_region_current_pixel_id;
                        parked_origin = 1;
                        act = 1;
                    } else if (cold_start || !pointer_available) {
                        if (state->travel_map_zoomed) {
                            origin_x = zoom_offset.x + 80.0f;
                            origin_y = 120.0f - zoom_offset.y;
                        }
                        act = 1;
                    } else if (cursor_bx >= 0.0f && cursor_bx < 320.0f &&
                               cursor_by >= 12.0f && cursor_by < 172.0f) {
                        if (state->travel_map_zoomed) {
                            origin_x = zoom_offset.x + cursor_bx * 0.5f;
                            origin_y = (80.0f - zoom_offset.y) +
                                       (cursor_by - 12.0f) * 0.5f;
                        } else {
                            origin_x = cursor_bx;
                            origin_y = cursor_by - 12.0f;
                        }
                        act = 1;
                    }
                }
                if (act) {
                    uint32_t begin =
                        dfu_travel_location_region_start[region];
                    uint32_t end =
                        dfu_travel_location_region_start[region + 1];
                    uint32_t index;
                    uint32_t potential = 0;
                    int best_index = -1;
                    float best_ppx = 0.0f;
                    float best_ppy = 0.0f;
                    float best_score = 0.0f;

                    for (index = begin; index < end; ++index) {
                        uint32_t row = dfu_travel_location_rows[index];
                        int32_t pixel_id = (int32_t)(row & 0x7FFFFu);
                        int32_t type = (int32_t)((row >> 25) & 0xFu);
                        int32_t mx;
                        int32_t my;
                        float repr_x;
                        float repr_y;
                        float ppx;
                        float ppy;
                        float dx;
                        float dy;
                        float score;
                        int ahead;

                        if (pixel_id == exclude_pixel)
                            continue;
                        if (snap_travel_type_filtered(
                                type, filter_dungeons, filter_temples,
                                filter_homes, filter_towns))
                            continue;
                        if (((row >> 30) & 1u) == 0u ||
                            ((row >> 31) & 1u) == 0u)
                            continue;
                        mx = pixel_id % 1000;
                        my = pixel_id / 1000;
                        if (region == 19) {
                            repr_x = (float)((mx - 60) * 4 + 2);
                            repr_y = (float)((my - 212) * 4 + 2);
                        } else if (region == 61) {
                            repr_x = (float)(440 + (mx - 440) * 4 +
                                             (mx >= 440 ? 2 : -2));
                            repr_y = (float)(340 + (my - 340) * 4 +
                                             (my >= 340 ? 2 : -2));
                        } else {
                            repr_x = (float)mx;
                            repr_y = (float)my;
                        }
                        ppx = repr_x - (float)origin_x32;
                        ppy = repr_y - (float)origin_y32;
                        if (state->travel_map_zoomed) {
                            if (ppx < zoom_offset.x ||
                                ppx >= zoom_offset.x + 160.0f ||
                                ppy < 80.0f - zoom_offset.y ||
                                ppy >= 160.0f - zoom_offset.y)
                                continue;
                        } else if (ppx < 0.0f || ppx >= 320.0f ||
                                   ppy < 0.0f || ppy >= 160.0f)
                            continue;
                        if (!parked_origin &&
                            fabsf(ppx - origin_x) <= 1.0f &&
                            fabsf(ppy - origin_y) <= 1.0f)
                            continue;
                        ++potential;
                        dx = ppx - origin_x;
                        dy = ppy - origin_y;
                        switch (direction) {
                        case DFU_UI_SNAP_RIGHT:
                            ahead = dx > 0.0f;
                            score = dx + fabsf(dy) * 2.0f;
                            break;
                        case DFU_UI_SNAP_LEFT:
                            ahead = dx < 0.0f;
                            score = -dx + fabsf(dy) * 2.0f;
                            break;
                        case DFU_UI_SNAP_DOWN:
                            ahead = dy > 0.0f;
                            score = dy + fabsf(dx) * 2.0f;
                            break;
                        default:
                            ahead = dy < 0.0f;
                            score = -dy + fabsf(dx) * 2.0f;
                            break;
                        }
                        if (!ahead)
                            continue;
                        if (best_index >= 0 && score >= best_score)
                            continue;
                        if (((row >> 29) & 1u) == 0u &&
                            !snap_travel_region_discovered(
                                state, pixel_id, 0))
                            continue;
                        best_index = (int)index;
                        best_score = score;
                        best_ppx = ppx;
                        best_ppy = ppy;
                    }
                    if (potential > 0) {
                        state->owned_dpad_mask |= bit;
                        if (best_index < 0) {
                            snap_diag(state, "navigate", direction,
                                      walk.target_count,
                                      "travel-region-no-neighbor");
                            return 1;
                        }
                        {
                            float screen_x;
                            float screen_y;

                            if (state->travel_map_zoomed) {
                                screen_x =
                                    panel_rect.x +
                                    ((best_ppx - zoom_offset.x) * 2.0f +
                                     1.0f) *
                                        scale_x;
                                screen_y =
                                    panel_rect.y +
                                    ((best_ppy - (80.0f - zoom_offset.y)) *
                                         2.0f +
                                     13.0f) *
                                        scale_y;
                            } else {
                                screen_x =
                                    panel_rect.x +
                                    (best_ppx + 0.5f) * scale_x;
                                screen_y =
                                    panel_rect.y +
                                    (best_ppy + 12.5f) * scale_y;
                            }
                            dfu_ui_snap_rect point;

                            if (screen_x < usable.x)
                                screen_x = usable.x;
                            if (screen_x > usable.x + usable.width - 1.0f)
                                screen_x = usable.x + usable.width - 1.0f;
                            if (screen_y < usable.y)
                                screen_y = usable.y;
                            if (screen_y > usable.y + usable.height - 1.0f)
                                screen_y = usable.y + usable.height - 1.0f;
                            point.x = screen_x - 1.0f;
                            point.y = screen_y - 1.0f;
                            point.width = 2.0f;
                            point.height = 2.0f;
                            if (!snap_write_cursor(state, &contract, &point,
                                                   cold_start)) {
                                snap_diag(state, "navigate", direction,
                                          walk.target_count,
                                          "travel-region-step-failed");
                                return 1;
                            }
                            state->travel_region_current_pixel_id =
                                (int32_t)(dfu_travel_location_rows[best_index] &
                                          0x7FFFFu);
                            state->travel_region_parked_region = region;
                            state->travel_region_parked_map_index =
                                map_index;
                            state->travel_region_parked_x = screen_x;
                            state->travel_region_parked_y = screen_y;
                            state->travel_region_parked_valid = 1;
                            state->travel_region_parked_zoom_x =
                                zoom_offset.x;
                            state->travel_region_parked_zoom_y =
                                zoom_offset.y;
                            state->travel_region_parked_zoomed =
                                state->travel_map_zoomed;
                            state->selected_cursor_x = state->live_cursor_x;
                            state->selected_cursor_y = state->live_cursor_y;
                            snap_diag_marker(state, "TRAVEL_REGION_SNAP",
                                             NULL);
                            return 1;
                        }
                    }
                }
            }
        }
    }
    if (walk.target_count == 0)
        return 0;
    if (cold_start)
        snap_exit_list_mode(state);
    if (cold_start)
        snap_clear_selection(state);
    if (snap_character_window_is(state, window) &&
        state->character_sheet_return_pending &&
        state->selected_identity == 0)
        character_return_restored = snap_character_restore_selection(
            state, window);
    if (snap_conversation_is_active(state) &&
        (direction == DFU_UI_SNAP_UP || direction == DFU_UI_SNAP_DOWN)) {
        const snap_target_metadata *selected_metadata =
            snap_metadata_for_identity(&walk, state->selected_identity);
        void *topic_listbox = snap_find_conversation_topic_listbox(state,
                                                                     panel);
        int reset_topic_selection = state->selected_identity == 0;

        if (!reset_topic_selection && state->selected_is_list_row &&
            (!selected_metadata || !selected_metadata->is_list_row ||
             selected_metadata->listbox != topic_listbox ||
             selected_metadata->list_index != state->selected_list_index))
            reset_topic_selection = 1;
        if (reset_topic_selection &&
            !snap_synchronize_conversation_topic_selection(
                state, window, panel, &contract, &usable, &walk)) {
            /* A category/mode change must not fall back to a stale native
             * cursor if the exact owner topic contract is temporarily absent. */
            snap_exit_list_mode(state);
            snap_clear_selection(state);
            snap_diag(state, "navigate", direction, walk.target_count,
                      "conversation-topic-sync-failed");
            return 1;
        }
        if (reset_topic_selection && state->selected_is_list_row) {
            /* The synchronizer has already written the owner-selected row to
             * InputManager.  The local contract still contains the stale
             * pre-sync cursor, so do not let the generic pointer comparison
             * discard the freshly established controller selection. */
            contract.x = state->selected_cursor_x;
            contract.y = state->selected_cursor_y;
            cold_start = 0;
        }
    }
    compare_cursor = !class_selection_synchronized &&
                     !npc_choice_selection_synchronized && !cold_start &&
                     !standard_list_selection_synchronized &&
                     !single_list_selection_synchronized &&
                     !wizard_selection_synchronized &&
                     !character_return_restored &&
                     !state->character_sheet_return_pending &&
                     state->selected_identity != 0 &&
                    (fabsf(contract.x - state->selected_cursor_x) > 0.5f ||
                     fabsf(contract.y - state->selected_cursor_y) > 0.5f);
    if (compare_cursor) {
        snap_exit_list_mode(state);
        snap_clear_selection(state);
    }
    reference_x = contract.x;
    reference_y = (float)contract.surface_height - contract.y;
    if (!cold_start && state->selected_identity == 0 &&
        contract.x >= 0.0f && contract.x < 16.0f &&
        contract.y >= 0.0f && contract.y < 16.0f &&
        contract.surface_width > 0 && contract.surface_height > 0) {
        /* The controller cursor armed at the un-moved mouse position (0,0)
         * before any real movement: that corner is not a user-chosen
         * reference, and from it Down geometrically finds nothing on the
         * start screen.  Treat it like the contract-unavailable cold path
         * and start from the surface centre instead. */
        reference_x = contract.surface_width * 0.5f;
        reference_y = contract.surface_height * 0.5f;
        cold_start = 1;
    }
    if (state->selected_identity != 0) {
        for (size_t index = 0; index < walk.target_count; ++index) {
            if (walk.targets[index].identity == state->selected_identity) {
                reference_x = walk.targets[index].rect.x +
                              walk.targets[index].rect.width * 0.5f;
                reference_y = walk.targets[index].rect.y +
                              walk.targets[index].rect.height * 0.5f;
                selected_present = 1;
                break;
            }
        }
        if (!selected_present) {
            if (snap_character_window_is(state, window) &&
                state->character_sheet_selected_identity ==
                    state->selected_identity)
                snap_character_forget_selection(state);
            snap_exit_list_mode(state);
            snap_clear_selection(state);
        }
    }
    state->owned_dpad_mask |= bit;
    if ((direction == DFU_UI_SNAP_LEFT || direction == DFU_UI_SNAP_RIGHT) &&
        state->slider_edit_active && state->slider_edit_component &&
        state->selected_identity == 0 && !selected_present &&
        state->setup_wizard_last_identity == state->slider_edit_component) {
        /* The cold/compare paths above cleared the selection before this
         * press (the wizard contract reads cold on device), but the edit
         * target is still the last wizard target: restore it so the step
         * gate below can consume Left/Right as edit steps. */
        for (size_t index = 0; index < walk.target_count; ++index) {
            if (walk.targets[index].identity ==
                (uintptr_t)state->slider_edit_component) {
                selected_present = 1;
                state->selected_identity = walk.targets[index].identity;
                break;
            }
        }
    }
    if ((direction == DFU_UI_SNAP_LEFT || direction == DFU_UI_SNAP_RIGHT) &&
        selected_present && state->selected_identity != 0 &&
        snap_wizard_controls_window_is(state, window) &&
        snap_component_is_slider(state,
                                 (void *)state->selected_identity) &&
        state->slider_edit_active &&
        state->slider_edit_component == (void *)state->selected_identity) {
        int step_result = snap_step_wizard_slider(
            state, (void *)state->selected_identity,
            direction == DFU_UI_SNAP_RIGHT ? 1 : -1);

        /* In edit mode a moved or clamped-at-bound step is consumed here
         * and focus stays on the slider; only a genuine failure falls
         * through to geometry. */
        if (step_result >= 0) {
            if (step_result > 0)
                (void)snap_park_slider_thumb(
                    state, (void *)state->selected_identity);
            snap_diag(state, "navigate", direction, walk.target_count,
                      "wizard-slider-step");
            return 1;
        }
    }
    list_action = SNAP_LIST_NOT_APPLICABLE;
    if (!cold_start && selected_present) {
        save_list_wrap = state->save_window_class &&
                         state->owner->api.object_get_class &&
                         state->owner->api.object_get_class(window) ==
                             state->save_window_class;
        list_action = snap_advance_list_row(
            state, &walk, direction, save_list_wrap, &advanced_listbox,
            &advanced_list_index);
        if (list_action == SNAP_LIST_BOUNDARY ||
            list_action == SNAP_LIST_BLOCKED) {
#if DFU_UI_SNAP_PHASE45_STANDARD_LIST_RUNTIME == 2 || \
    DFU_UI_SNAP_PHASE45_STANDARD_LIST_RUNTIME == 3
            if (standard_list_active)
                snap_standard_list_b_marker(
                    state, direction,
                    list_action == SNAP_LIST_BOUNDARY
                        ? "NAVIGATION_OK" : "NAVIGATION_FAIL",
                    list_action == SNAP_LIST_BOUNDARY
                        ? "boundary" : "blocked");
#endif
            snap_diag(state, "navigate", direction, walk.target_count,
                      list_action == SNAP_LIST_BOUNDARY
                          ? "list-boundary"
                          : "list-advance-blocked");
            return 1;
        }
        if (list_action == SNAP_LIST_MOVED) {
            memset(&walk, 0, sizeof(walk));
            walk.admit_controls = snap_wizard_controls_window_is(state, window);
            snap_collect_panel(state, panel, &usable, 0, &walk);
            for (size_t index = 0; index < walk.target_count; ++index) {
                if (walk.metadata[index].is_list_row &&
                    walk.metadata[index].listbox == advanced_listbox &&
                    walk.metadata[index].list_index == advanced_list_index) {
                    chosen_index = index;
                    forced_list_target = 1;
                    break;
                }
            }
            if (!forced_list_target) {
                snap_exit_list_mode(state);
                snap_clear_selection(state);
#if DFU_UI_SNAP_PHASE45_STANDARD_LIST_RUNTIME == 2 || \
    DFU_UI_SNAP_PHASE45_STANDARD_LIST_RUNTIME == 3
                if (standard_list_active)
                    snap_standard_list_b_marker(
                        state, direction, "NAVIGATION_FAIL",
                        "target-not-visible");
#endif
                snap_diag(state, "navigate", direction, walk.target_count,
                          "list-target-not-visible");
                return 1;
            }
        }
    }
    if (!forced_list_target && wizard_admitted &&
        !state->setup_wizard_pointer_owned) {
        if (state->setup_wizard_focus == 2) {
            if (direction == DFU_UI_SNAP_DOWN) {
                state->owned_dpad_mask |= bit;
                return 1;
            }
            {
                int target_focus = direction == DFU_UI_SNAP_RIGHT ? 0 : 1;

                if (snap_setup_wizard_establish(
                        state, window, panel, &contract, &usable, &walk,
                        target_focus, 1)) {
                    snap_diag(state, "navigate", direction, walk.target_count,
                              "wizard-list-focus");
                    return 1;
                }
            }
            state->owned_dpad_mask |= bit;
            return 1;
        }
        if ((direction == DFU_UI_SNAP_LEFT ||
             direction == DFU_UI_SNAP_RIGHT) &&
            state->setup_wizard_focus >= 0 &&
            state->setup_wizard_focus <= 1) {
            int next_focus;

            if (state->repeat_dispatch) {
                state->owned_dpad_mask |= bit;
                return 1;
            }
            next_focus = (state->setup_wizard_focus +
                          (direction == DFU_UI_SNAP_RIGHT ? 1 : 2)) % 3;
            if (next_focus == 2) {
                if (snap_setup_wizard_focus_test(state, &walk, &contract)) {
                    snap_diag(state, "navigate", direction, walk.target_count,
                              "wizard-focus-test");
                    return 1;
                }
            } else if (snap_setup_wizard_establish(
                           state, window, panel, &contract, &usable, &walk,
                           next_focus, 1)) {
                snap_diag(state, "navigate", direction, walk.target_count,
                          "wizard-list-focus");
                return 1;
            }
            state->owned_dpad_mask |= bit;
            return 1;
        }
    }
    if (!forced_list_target && single_list_active &&
        (direction == DFU_UI_SNAP_UP || direction == DFU_UI_SNAP_DOWN)) {
        /* A live single-list surface never reaches the flat geometry walker
         * for UP/DOWN: the owner row above is the only authority. */
        state->owned_dpad_mask |= bit;
        snap_diag(state, "navigate", direction, walk.target_count,
                  "single-list-no-row");
        return 1;
    }
    if (!forced_list_target && !wizard_column_chosen &&
        snap_wizard_controls_window_is(state, window)) {
        wizard_column_current = (uintptr_t)state->selected_identity;
        if (wizard_column_current == 0 && cold_start &&
            state->setup_wizard_last_identity) {
            /* Selection was cleared between presses (contract unavailable
             * resets it at the surface centre); resume from the last
             * wizard target instead of cold-restarting every press. */
            for (size_t index = 0; index < walk.target_count; ++index) {
                if (!walk.metadata[index].is_list_row &&
                    walk.targets[index].identity ==
                        (uintptr_t)state->setup_wizard_last_identity) {
                    wizard_column_current = walk.targets[index].identity;
                    reference_x = walk.targets[index].rect.x +
                                  walk.targets[index].rect.width * 0.5f;
                    reference_y = walk.targets[index].rect.y +
                                  walk.targets[index].rect.height * 0.5f;
                    selected_present = 1;
                    break;
                }
            }
        }
        if (state->selected_identity == 0 && wizard_column_current == 0 &&
            !state->repeat_dispatch &&
            snap_setup_wizard_window_is(state, window) &&
            !wizard_admitted) {
            /* Cold origin in the wizard Options stage: first/last real
             * option (Checkbox/Slider) in reading order, instead of the
             * generic centre-lane winner (Play). */
            size_t best_index = 0;
            int found = 0;
            int want_last = direction == DFU_UI_SNAP_UP ||
                            direction == DFU_UI_SNAP_LEFT;

            for (size_t index = 0; index < walk.target_count; ++index) {
                void *component = (void *)walk.targets[index].identity;
                int after_best;

                if (walk.metadata[index].is_list_row ||
                    (!snap_component_is_checkbox(state, component) &&
                     !snap_component_is_slider(state, component)))
                    continue;
                if (!found) {
                    best_index = index;
                    found = 1;
                    continue;
                }
                after_best =
                    walk.targets[index].rect.y >
                        walk.targets[best_index].rect.y ||
                    (walk.targets[index].rect.y ==
                         walk.targets[best_index].rect.y &&
                     walk.targets[index].rect.x >
                         walk.targets[best_index].rect.x);
                if (want_last ? after_best : !after_best &&
                       (walk.targets[index].rect.y <
                            walk.targets[best_index].rect.y ||
                        (walk.targets[index].rect.y ==
                             walk.targets[best_index].rect.y &&
                         walk.targets[index].rect.x <
                             walk.targets[best_index].rect.x))) {
                    best_index = index;
                }
            }
            if (found) {
                chosen_index = best_index;
                wizard_column_chosen = 1;
            }
        } else if (selected_present && wizard_column_current != 0 &&
                   !cold_start) {
            size_t column_index;

            if (dfu_ui_snap_choose_column_target(
                    walk.targets, walk.target_count, wizard_column_current,
                    reference_x, reference_y, direction,
                    &column_index) == 0 &&
                !walk.metadata[column_index].is_list_row) {
                chosen_index = column_index;
                wizard_column_chosen = 1;
            }
        }
    }
    if (!forced_list_target && !wizard_column_chosen && (cold_start
             ? dfu_ui_snap_choose_initial_target(
                   walk.targets, walk.target_count, reference_x, reference_y,
                   direction, &chosen_index)
             : dfu_ui_snap_choose_target(
                   walk.targets, walk.target_count, state->selected_identity,
                   reference_x, reference_y, direction, &chosen_index)) != 0) {
#if DFU_UI_SNAP_PHASE45_STANDARD_LIST_RUNTIME == 2 || \
    DFU_UI_SNAP_PHASE45_STANDARD_LIST_RUNTIME == 3
        if (standard_list_active)
            snap_standard_list_b_marker(state, direction, "NAVIGATION_FAIL",
                                        "no-neighbor");
#endif
        snap_diag(state, "navigate", direction, walk.target_count,
                  "no-neighbor");
        return 1;
    }
    chosen = &walk.targets[chosen_index];
    if (walk.metadata[chosen_index].is_list_row) {
        if (!snap_select_list_target(state, &walk.metadata[chosen_index])) {
            snap_exit_list_mode(state);
            snap_clear_selection(state);
#if DFU_UI_SNAP_PHASE45_STANDARD_LIST_RUNTIME == 2 || \
    DFU_UI_SNAP_PHASE45_STANDARD_LIST_RUNTIME == 3
            if (standard_list_active)
                snap_standard_list_b_marker(
                    state, direction, "NAVIGATION_FAIL", "list-select");
#endif
            snap_diag(state, "navigate", direction, walk.target_count,
                      "list-select-failed");
            return 1;
        }
    } else {
        snap_exit_list_mode(state);
    }
    if (class_selection_synchronized && forced_list_target && class_active &&
        walk.metadata[chosen_index].is_list_row &&
        walk.metadata[chosen_index].listbox == advanced_listbox) {
        if (!snap_commit_class_selection(
                state, window, advanced_listbox, advanced_list_index,
                walk.targets[chosen_index].identity)) {
            snap_exit_list_mode(state);
            snap_clear_selection(state);
            snap_diag(state, "navigate", direction, walk.target_count,
                      "class-semantic-commit-failed");
            return 1;
        }
        snap_diag(state, "navigate", direction, walk.target_count,
                  "class-semantic-moved");
        return 1;
    }
    initialize_controller = cold_start;
    if ((npc_choice_active && !walk.metadata[chosen_index].is_list_row
             ? !snap_write_choice_cursor(state, &contract, &chosen->rect,
                                         initialize_controller)
             : !snap_write_cursor(state, &contract, &chosen->rect,
                                  initialize_controller))) {
        snap_exit_list_mode(state);
        snap_clear_selection(state);
#if DFU_UI_SNAP_PHASE45_STANDARD_LIST_RUNTIME == 2 || \
    DFU_UI_SNAP_PHASE45_STANDARD_LIST_RUNTIME == 3
        if (standard_list_active)
            snap_standard_list_b_marker(state, direction, "NAVIGATION_FAIL",
                                        "cursor-write");
#endif
        snap_diag(state, "navigate", direction, walk.target_count,
                  "cursor-write-failed");
        return 1;
    }
    if (npc_choice_active && !walk.metadata[chosen_index].is_list_row) {
        state->selected_cursor_x = state->live_cursor_x;
        state->selected_cursor_y = state->live_cursor_y;
    } else if (!dfu_ui_snap_cursor_for_rect(
                   &chosen->rect, contract.surface_width,
                   contract.surface_height, &state->selected_cursor_x,
                   &state->selected_cursor_y)) {
        snap_exit_list_mode(state);
        snap_clear_selection(state);
        return 1;
    }
    if (state->slider_edit_active &&
        chosen->identity != (uintptr_t)state->slider_edit_component)
        snap_slider_edit_end(state);
    state->selected_identity = chosen->identity;
    state->selected_listbox = walk.metadata[chosen_index].listbox;
    state->selected_list_index = walk.metadata[chosen_index].list_index;
    state->selected_is_list_row = walk.metadata[chosen_index].is_list_row;
    if (npc_choice_active) {
        state->npc_choice_pointer_owned = 0;
        state->npc_choice_default_armed = 0;
        state->npc_choice_saved_identity = chosen->identity;
    }
    snap_character_remember_selection(state, window);
    if (state->selected_is_list_row) {
        snap_enter_list_mode(state);
        if (snap_conversation_is_active(state) &&
            state->selected_listbox ==
                snap_find_conversation_topic_listbox(state, panel)) {
            state->conversation_controller_selection_valid = 1;
            state->conversation_pointer_owned = 0;
            (void)snap_clear_list_hover(state, state->selected_listbox);
        }
    }
    if (snap_wizard_controls_window_is(state, window)) {
        char wizard_detail[256];

        state->setup_wizard_last_identity = (void *)chosen->identity;
        const char *wizard_kind =
            walk.metadata[chosen_index].is_list_row
                ? "row"
                : snap_component_is_checkbox(state, (void *)chosen->identity)
                      ? "checkbox"
                      : snap_component_is_slider(state,
                                                 (void *)chosen->identity)
                            ? "slider"
                            : "button";

        (void)snprintf(
            wizard_detail, sizeof(wizard_detail),
            "dir=%d ref=%.0f,%.0f to=%.0f,%.0f,%.0f,%.0f kind=%s cold=%d "
            "col=%d count=%zu",
            (int)direction, (double)reference_x, (double)reference_y,
            (double)chosen->rect.x, (double)chosen->rect.y,
            (double)chosen->rect.width, (double)chosen->rect.height,
            wizard_kind, cold_start, wizard_column_chosen,
            walk.target_count);
        dfu_diag_emit("wizard-nav", wizard_detail);
    }
    snap_diag(state, "navigate", direction, walk.target_count, "moved");
#if DFU_UI_SNAP_PHASE45_STANDARD_LIST_RUNTIME == 2 || \
    DFU_UI_SNAP_PHASE45_STANDARD_LIST_RUNTIME == 3
    if (standard_list_active)
        snap_standard_list_b_marker(state, direction, "NAVIGATION_OK", "moved");
#endif
    return 1;
}

static void snap_arm_repeat(dfu_ui_snap *state,
                            dfu_ui_snap_direction direction)
{
    if (!state)
        return;
    state->repeat_active = 1;
    state->repeat_class_owned =
        (direction == DFU_UI_SNAP_UP || direction == DFU_UI_SNAP_DOWN) &&
        snap_class_semantic_selection_active(state);
    state->repeat_direction = direction;
    state->repeat_next_ns = 0;
}

/* L1/R1 press the spell book's own UP/DOWN buttons (the sort/swap buttons),
 * exactly like clicking them: the selected spell moves one row.  Scoped to the
 * exact owner window, so every other window keeps the stock shoulder
 * functions (AutoRun, Switch Hand, travel-map zoom, OSK caret). */
int dfu_ui_snap_handle_spellbook_shoulder(dfu_ui_snap *state, int up, int down)
{
    dfu_osk_ui_pointer_contract contract;
    dfu_ui_snap_rect usable;
    void *window = NULL;
    void *panel = NULL;
    void *button = NULL;
    void *field;
    int active;
    int ok;
    unsigned bit = up ? 1u : 2u;

    if (!state || !state->owner || !state->controller_mode)
        return 0;
    /* One click per press, like the owner button.  The release of an edge this
     * handler consumed must stay consumed even when the window changed in
     * between, or the guest sees a release without its press. */
    if (!down)
    {
        if ((state->spellbook_shoulder_owned & bit) == 0u)
            return 0;
        state->spellbook_shoulder_owned &= ~bit;
        return 1;
    }
    if ((state->spellbook_shoulder_owned & bit) != 0u)
        return 1;
    if (!state->spellbook_window_class || !state->owner->api.object_get_class ||
        !state->owner->api.field_get_value || !snap_resolve(state) ||
        !state->component_trigger_mouse_click_method ||
        dfu_osk_is_visible(state->owner))
        return 0;
    if (!snap_get_navigation_contract(state, &contract) ||
        !snap_active_window(state, &contract, &window, &panel, &usable,
                            &active) ||
        !active || !window)
        return 0;
    if (state->owner->api.object_get_class(window) !=
        state->spellbook_window_class)
        return 0;
    field = up ? state->spellbook_up_field : state->spellbook_down_field;
    if (!field)
        return 0;
    state->owner->api.field_get_value(window, field, &button);
    if (!button)
        return 0;
    (void)snap_invoke(state->owner, state->component_trigger_mouse_click_method,
                      button, NULL, &ok);
    if (!ok)
        return 0;
    /* The swap moved the selected spell and the owner's SelectPrevious/Next
     * updated SelectedIndex.  The snap's cached row index still points at the
     * old position, and A would force that index back before UseSelectedItem:
     * it would cast the neighbour and remember the wrong spell, and the next
     * open would preselect the old row.
     *
     * Re-adopt the book's own list: read SelectedIndex, cache it and keep list
     * ownership, so A always resolves through the owner row instead of a
     * pointer click parked on the row the spell used to occupy. */
    if (state->spellbook_listbox_field &&
        state->listbox_selected_index_method) {
        void *listbox = NULL;

        state->owner->api.field_get_value(window, state->spellbook_listbox_field,
                                          &listbox);
        if (listbox) {
            int32_t index = -1;

            if (snap_read_i32(state->owner,
                              state->listbox_selected_index_method, listbox,
                              &index) &&
                index >= 0) {
                state->selected_listbox = listbox;
                state->selected_list_index = index;
                state->selected_is_list_row = 1;
                snap_enter_list_mode(state);
            }
        }
    }
    state->spellbook_shoulder_owned |= bit;
    return 1;
}

int dfu_ui_snap_handle_button(dfu_ui_snap *state,
                              dfu_ui_snap_direction direction, int down)
{
    unsigned bit;
    unsigned modal_bit;
    int already_owned;
    int consumed;

    if (!state || direction < DFU_UI_SNAP_UP ||
        direction > DFU_UI_SNAP_RIGHT)
        return 0;
    bit = 1u << (unsigned)direction;
    if (down && !state->repeat_dispatch)
        state->cursor_pointer_latched = 0;
    /* The carried-level and modal fences are indexed by the pinned controller
     * button, so their D-pad bit is the direction bit, not 1u << direction
     * (which is A..Y). */
    modal_bit = DFU_UI_SNAP_DIRECTION_BIT(direction);
    if ((state->npc_choice_blocked_dpad_mask & bit) != 0u) {
        if (!down)
            state->npc_choice_blocked_dpad_mask &= ~bit;
        return 1;
    }
    if ((state->standard_list_blocked_mask & snap_source_dpad_bit(direction)) !=
        0u) {
        if (!down)
            state->standard_list_blocked_mask &= ~snap_source_dpad_bit(direction);
        return 1;
    }
    if ((state->modal_blocked_mask & modal_bit) != 0u) {
        if (!down)
            state->modal_blocked_mask &= ~modal_bit;
        return 1;
    }
#if DFU_UI_SNAP_PHASE45_STANDARD_LIST_RUNTIME == 1
    if (down)
        state->standard_list_probe_armed = 1;
#endif
    already_owned = (state->owned_dpad_mask & bit) != 0u;
    consumed = snap_handle_button_once(state, direction, down);
    if (!down) {
        if (state->repeat_direction == direction)
            snap_stop_repeat(state);
    } else if (!already_owned && !state->repeat_dispatch) {
        /* A new direction owns the repeat clock.  Clear the old direction
         * even when this edge finds no UI target, so it cannot continue
         * repeating after a direction change. */
        snap_stop_repeat(state);
        if (consumed
#if DFU_UI_SNAP_PHASE45_STANDARD_LIST_RUNTIME == 2 || \
    DFU_UI_SNAP_PHASE45_STANDARD_LIST_RUNTIME == 3
            && (state->standard_list_blocked_mask &
                snap_source_dpad_bit(direction)) == 0u
#endif
        )
            snap_arm_repeat(state, direction);
    }
    return consumed;
}

void dfu_ui_snap_tick_frame(dfu_ui_snap *state, uint64_t now_ns,
                            int automap_update_due)
{
    dfu_osk_ui_pointer_contract class_contract;
    dfu_ui_snap_rect class_usable;
    void *class_window = NULL;
    void *class_panel = NULL;
    unsigned bit;
    int consumed;
    uintptr_t previous_identity;
    uint64_t initial_delay;
    uint64_t interval;

    if (!state || !state->controller_mode || now_ns == 0)
        return;
    if (state->owner && dfu_osk_is_visible(state->owner)) {
        dfu_ui_snap_cancel_modal(state);
        return;
    }
    /* Observe both exact owner boundaries every input poll so a Travel Map
     * close, zoom toggle, or map-index change clears right-stick state before
     * the graphics bridge republishes cursor axes. */
    snap_fast_travel_observe_window(state);
    snap_travel_map_observe_window(state);
    snap_automap_observe_window(state);
    snap_trade_observe_window(state);
#if DFU_UI_SNAP_PHASE45_STANDARD_LIST_RUNTIME == 1
    snap_standard_list_observe_window(state);
    state->standard_list_probe_armed = 0;
#else
    snap_phase44_food_list_observe_window(state);
#endif
#if DFU_UI_SNAP_PHASE45_STANDARD_LIST_RUNTIME == 2
    /* Candidate B never re-enters the adapter from frame polling.
     * A physically held edge is handled only by the next explicit input
     * callback after release/repress. */
    if (state->standard_list_probe_armed) {
        snap_stop_repeat(state);
        return;
    }
#endif
#if DFU_UI_SNAP_PHASE45_STANDARD_LIST_RUNTIME == 3
    /* Candidate C permits the existing common repeat scheduler to continue,
     * but only while the already-admitted exact picker remains the active
     * state owner.  This validation is deliberately state-only. */
    if (state->repeat_active && state->standard_list_probe_armed &&
        !snap_standard_list_repeat_owner_active(state)) {
        snap_stop_repeat(state);
        return;
    }
#endif
    /* O(1) only: retires an adopted single-list surface whose window is no
     * longer topmost so its hidden cursor cannot outlive the owner. */
    snap_single_list_observe_window(state);
    if (state->slider_edit_active &&
        state->selected_identity !=
            (uintptr_t)state->slider_edit_component)
        snap_slider_edit_end(state);
    snap_setup_wizard_observe_window(state);
    snap_npc_choice_observe_window(state);
    if (automap_update_due)
        snap_automap_tick(state, now_ns);
    if (!state->repeat_active || state->repeat_dispatch)
        return;
    if (state->repeat_class_owned &&
        ((state->repeat_direction != DFU_UI_SNAP_UP &&
          state->repeat_direction != DFU_UI_SNAP_DOWN) ||
         !snap_class_semantic_selection_active(state) ||
         !snap_class_select_window(state, &class_contract, &class_window,
                                   &class_panel, &class_usable) ||
         class_window != state->class_window)) {
        snap_stop_repeat(state);
        return;
    }
    initial_delay = state->repeat_class_owned
                        ? DFU_UI_SNAP_CLASS_REPEAT_INITIAL_NS
                        : DFU_UI_SNAP_REPEAT_INITIAL_NS;
    interval = state->repeat_class_owned
                   ? DFU_UI_SNAP_CLASS_REPEAT_INTERVAL_NS
                   : DFU_UI_SNAP_REPEAT_INTERVAL_NS;
    if (state->repeat_next_ns == 0) {
        state->repeat_next_ns = now_ns > UINT64_MAX - initial_delay
                                   ? UINT64_MAX
                                   : now_ns + initial_delay;
        return;
    }
    if (now_ns < state->repeat_next_ns)
        return;
    if (state->repeat_direction < DFU_UI_SNAP_UP ||
        state->repeat_direction > DFU_UI_SNAP_RIGHT) {
        snap_stop_repeat(state);
        return;
    }
    bit = 1u << (unsigned)state->repeat_direction;
    if ((state->owned_dpad_mask & bit) == 0u) {
        snap_stop_repeat(state);
        return;
    }
    state->repeat_next_ns = now_ns > UINT64_MAX - interval
                                 ? UINT64_MAX
                                 : now_ns + interval;
    previous_identity = state->selected_identity;
    {
        int32_t slider_value_before = 0;
        int slider_value_before_ok = 0;
        float live_before_x = state->live_cursor_x;
        float live_before_y = state->live_cursor_y;
        int live_before_valid = state->live_cursor_valid;

        if (state->slider_edit_active && state->slider_edit_component &&
            (state->repeat_direction == DFU_UI_SNAP_LEFT ||
             state->repeat_direction == DFU_UI_SNAP_RIGHT))
            slider_value_before_ok = snap_read_i32(
                state->owner, state->slider_get_value_method,
                state->slider_edit_component, &slider_value_before);
        state->repeat_dispatch = 1;
        state->owned_dpad_mask &= ~bit;
        consumed = snap_handle_button_once(state, state->repeat_direction, 1);
        state->owned_dpad_mask |= bit;
        state->repeat_dispatch = 0;
        if (!consumed || !state->repeat_active)
            snap_stop_repeat(state);
        else if (slider_value_before_ok) {
            int32_t slider_value_after;

            if (!state->slider_edit_active ||
                !snap_read_i32(state->owner, state->slider_get_value_method,
                               state->slider_edit_component,
                               &slider_value_after) ||
                slider_value_after == slider_value_before)
                snap_stop_repeat(state);
        } else if (live_before_valid && state->live_cursor_valid &&
                   (fabsf(state->live_cursor_x - live_before_x) > 0.5f ||
                    fabsf(state->live_cursor_y - live_before_y) > 0.5f)) {
            /* Cursor-only step (race-select map): keep repeating while
             * the cursor actually moves. */
        } else if (state->selected_identity == previous_identity)
            snap_stop_repeat(state);
    }
}

void dfu_ui_snap_tick(dfu_ui_snap *state, uint64_t now_ns)
{
    dfu_ui_snap_tick_frame(state, now_ns, 1);
}

int dfu_ui_snap_activate_current(dfu_ui_snap *state)
{
    int32_t selected_index;
    int32_t target_index;
    int ok;
    void *activated_listbox;
    void *parameters[1];

    if (!state || !state->owner || !state->selected_is_list_row ||
        !state->selected_listbox || state->selected_list_index < 0 ||
        !state->listbox_selected_index_method ||
        !state->listbox_select_index_method ||
        !state->listbox_use_selected_item_method)
    {
        snap_a_trace(state, "guard");
        return 0;
    }
    /* The owner's row becomes authoritative when the list was rebuilt under
     * the cached row: the spell book re-selects the last used spell from
     * OnPush, the L1/R1 swap buttons rebuild the list, and every reopen
     * allocates new ListItems.  In that case the cached item identity no
     * longer exists at the cached index, so forcing it back either casts the
     * neighbour or fails closed and A goes silent.  When the list was not
     * rebuilt, keep the established repair path (the snapped row wins). */
    {
        int32_t owner_index = -1;
        uintptr_t owner_identity = 0;
        uintptr_t cached_identity = 0;
        int cache_stale = 0;

        if (!snap_read_i32(state->owner, state->listbox_selected_index_method,
                           state->selected_listbox, &owner_index))
        {
            snap_a_trace(state, "owner-read-fail");
            return 0;
        }
        if (owner_index >= 0 && state->selected_identity != 0 &&
            snap_listbox_item_identity_at(state, state->selected_listbox,
                                          state->selected_list_index,
                                          &cached_identity) &&
            cached_identity != state->selected_identity &&
            snap_listbox_item_identity_at(state, state->selected_listbox,
                                          owner_index, &owner_identity))
            cache_stale = 1;
        if (cache_stale)
        {
            state->selected_list_index = owner_index;
            state->selected_identity = owner_identity;
            snap_a_trace(state, "adopt-owner-row");
        }
    }
    /* The cached row was admitted earlier.  If the list has since shrunk or
     * been rebuilt under it, forcing the stale index back only consumed the
     * press: the owner ignored the out-of-range SelectIndex and the A edge was
     * lost.  Fail closed and let the owner's own highlight stay authoritative;
     * the next D-pad edge rebases the snap selection. */
    {
        int32_t count = 0;
        uintptr_t identity = 0;
        int identity_known = snap_listbox_item_identity_at(
            state, state->selected_listbox, state->selected_list_index,
            &identity);
        int count_known = snap_listbox_item_count(
            state, state->selected_listbox, &count);
        if ((count_known && state->selected_list_index >= count) ||
            (identity_known && state->selected_identity != 0 &&
             identity != state->selected_identity)) {
            snap_a_trace(state, "stale-cleared");
            snap_exit_list_mode(state);
            snap_clear_selection(state);
            return 0;
        }
    }
    activated_listbox = state->selected_listbox;
    snap_reapply_live_list_cursor(state);
    if (!snap_read_i32(state->owner, state->listbox_selected_index_method,
                       state->selected_listbox, &selected_index))
    {
        snap_a_trace(state, "reread-fail");
        return 0;
    }
    if (selected_index != state->selected_list_index) {
        target_index = state->selected_list_index;
        parameters[0] = &target_index;
        (void)snap_invoke(state->owner, state->listbox_select_index_method,
                          state->selected_listbox, parameters, &ok);
        if (!ok ||
            !snap_read_i32(state->owner,
                           state->listbox_selected_index_method,
                           state->selected_listbox, &selected_index) ||
            selected_index != target_index)
        {
            snap_a_trace(state, "force-fail");
            return 0;
        }
    }
    (void)snap_invoke(state->owner, state->listbox_use_selected_item_method,
                      state->selected_listbox, NULL, &ok);
    snap_a_trace(state, ok ? "use-ok" : "use-fail");
    if (ok)
        snap_resynchronize_conversation_after_activation(state,
                                                         activated_listbox);
    return ok;
}

static int snap_pointer_in_rect(const dfu_osk_ui_pointer_contract *pointer,
                                const dfu_ui_snap_rect *rect)
{
    float top_left_y;

    if (!pointer || !rect || pointer->surface_height <= 0 ||
        !isfinite(pointer->x) || !isfinite(pointer->y))
        return 0;
    top_left_y = (float)pointer->surface_height - pointer->y;
    return pointer->x >= rect->x && pointer->x < rect->x + rect->width &&
           top_left_y >= rect->y &&
           top_left_y < rect->y + rect->height;
}

static int snap_find_confirmation_choices(
    dfu_ui_snap *state, snap_confirmation_choices *choices)
{
    dfu_osk_ui_pointer_contract contract;
    dfu_ui_snap_rect usable;
    snap_walk walk;
    void *window = NULL;
    void *panel = NULL;
    int active;
    int pointer_available;
    int surface_width;
    int surface_height;
    int yes_count = 0;
    int no_count = 0;

    if (!state || !choices || !state->owner || !state->controller_mode ||
        !state->owner->api.object_get_class || !snap_resolve(state) ||
        !state->message_box_class || !state->component_tag_method ||
        !state->component_trigger_mouse_click_method)
        return 0;
    memset(choices, 0, sizeof(*choices));
    pointer_available = dfu_osk_get_ui_pointer_contract(state->owner,
                                                        &contract);
    if (!pointer_available) {
        if (!dfu_osk_get_ui_surface_contract(state->owner, &surface_width,
                                             &surface_height))
            return 0;
        contract.x = (float)surface_width * 0.5f;
        contract.y = (float)surface_height * 0.5f;
        contract.surface_width = surface_width;
        contract.surface_height = surface_height;
    }
    if (!snap_active_window(state, &contract, &window, &panel, &usable,
                            &active) ||
        !active ||
        state->owner->api.object_get_class(window) != state->message_box_class)
        return 0;

    memset(&walk, 0, sizeof(walk));
    snap_collect_panel(state, panel, &usable, 0, &walk);
    if (walk.overflow)
        return 0;
    for (size_t index = 0; index < walk.target_count; ++index) {
        int32_t tag;
        void *button = (void *)(uintptr_t)walk.targets[index].identity;

        if (walk.metadata[index].is_list_row ||
            !snap_read_i32(state->owner, state->component_tag_method, button,
                           &tag))
            continue;
        if (tag == DFU_UI_SNAP_MESSAGE_BOX_YES) {
            if (++yes_count != 1)
                return 0;
            choices->yes_button = button;
            choices->yes_rect = walk.targets[index].rect;
        } else if (tag == DFU_UI_SNAP_MESSAGE_BOX_NO) {
            if (++no_count != 1)
                return 0;
            choices->no_button = button;
            choices->no_rect = walk.targets[index].rect;
        }
    }
    if (yes_count != 1 || no_count != 1)
        return 0;
    choices->window = window;
    choices->pointer = contract;
    choices->pointer_available = pointer_available;
    return 1;
}

static int snap_confirmation_choice_explicit(
    const dfu_ui_snap *state, const snap_confirmation_choices *choices)
{
    if (!state || !choices)
        return 1;
    if (state->active_window == choices->window &&
        (state->selected_identity ==
             (uintptr_t)choices->yes_button ||
         state->selected_identity == (uintptr_t)choices->no_button))
        return 1;
    /* A pointer inherited across modal entry is stale.  It must not veto the
     * existing generic A/B confirmation route until real pointer movement. */
    if (state->pointer_stale_for_new_modal)
        return 0;
    if (choices->pointer_available &&
        (snap_pointer_in_rect(&choices->pointer, &choices->yes_rect) ||
         snap_pointer_in_rect(&choices->pointer, &choices->no_rect)))
        return 1;
    return 0;
}

/* B while a slider edit is active cancels it: restore the value saved on
 * entry and consume the edge so it cannot also act as Back/Close. */
static int snap_slider_edit_cancel(dfu_ui_snap *state)
{
    void *parameters[1];
    int32_t saved;
    int ok;

    if (!state || !state->owner || !state->slider_edit_active ||
        !state->slider_edit_component || !state->slider_set_value_method)
        return 0;
    {
        void *component = state->slider_edit_component;

        if (!snap_component_is_slider(state, component)) {
            snap_slider_edit_end(state);
            return 1;
        }
        saved = state->slider_edit_saved_value;
        parameters[0] = &saved;
        (void)snap_invoke(state->owner, state->slider_set_value_method,
                          component, parameters, &ok);
        snap_slider_edit_end(state);
        (void)snap_park_slider_thumb(state, component);
    }
    return 1;
}

/* Advanced Settings has no B/Back route in the owner (AllowCancel is off
 * and only its Close button saves and pops).  Its Close button is the small
 * bottom-centre Button added directly to the NativePanel, so B activates
 * exactly that owner button through the authentic click path. */
static int snap_advanced_close_on_b(dfu_ui_snap *state)
{
    dfu_osk_ui_pointer_contract contract;
    dfu_ui_snap_rect usable;
    dfu_ui_snap_rect native_rect;
    void *window = NULL;
    void *panel = NULL;
    void *components;
    void *native_panel;
    void *boxed_count;
    void *unboxed_count;
    int32_t count;
    void *parameters[1];
    int active = 0;
    snap_walk walk;
    void *close_button = NULL;
    float best_y = -1.0f;
    float center_x;
    float native_bottom;
    int ok;

    if (!state || !state->owner || !state->advanced_settings_window_class ||
        !state->owner->api.object_get_class ||
        !state->component_trigger_mouse_click_method ||
        !state->panel_components_method || !state->collection_count_method ||
        !state->collection_item_method || !state->component_rectangle_method)
        return 0;
    if (!snap_get_navigation_contract(state, &contract) ||
        !snap_active_window(state, &contract, &window, &panel, &usable,
                            &active) ||
        !active || !window ||
        state->owner->api.object_get_class(window) !=
            state->advanced_settings_window_class)
        return 0;
    /* The first ParentPanel component is the NativePanel (added by the
     * window constructor before anything else).  Its screen rectangle is
     * the resolution-independent reference for the bottom-centre Close
     * button (25x9 in a 320x200 panel). */
    components = snap_invoke(state->owner, state->panel_components_method,
                             panel, NULL, &ok);
    if (!ok || !components)
        return 0;
    boxed_count = snap_invoke(state->owner, state->collection_count_method,
                              components, NULL, &ok);
    if (!ok || !boxed_count || !state->owner->api.object_unbox)
        return 0;
    unboxed_count = state->owner->api.object_unbox(boxed_count);
    if (!unboxed_count)
        return 0;
    memcpy(&count, unboxed_count, sizeof(count));
    if (count <= 0)
        return 0;
    /* Component[0] is the ParentPanel Outline, not the NativePanel: pick
     * the first component whose exact class is Panel (the NativePanel was
     * constructed as a plain Panel; the Outline is an Outline subclass). */
    native_panel = NULL;
    for (int32_t component_index = 0; component_index < count;
         ++component_index) {
        void *candidate;

        parameters[0] = &component_index;
        candidate = snap_invoke(state->owner, state->collection_item_method,
                                components, parameters, &ok);
        if (!ok || !candidate)
            break;
        if (state->owner->api.object_get_class &&
            state->owner->api.object_get_class(candidate) ==
                state->panel_class) {
            native_panel = candidate;
            break;
        }
    }
    if (!ok || !native_panel ||
        !snap_read_rect(state->owner, state->component_rectangle_method,
                        native_panel, &native_rect) ||
        native_rect.width <= 0.0f || native_rect.height <= 0.0f)
        return 0;
    memset(&walk, 0, sizeof(walk));
    snap_collect_panel(state, panel, &usable, 0, &walk);
    if (walk.overflow)
        return 0;
    center_x = native_rect.x + native_rect.width * 0.5f;
    native_bottom = native_rect.y + native_rect.height;
    for (size_t index = 0; index < walk.target_count; ++index) {
        const dfu_ui_snap_rect *rect = &walk.targets[index].rect;

        if (rect->width <= native_rect.width * 0.11f &&
            rect->height <= native_rect.height * 0.08f &&
            fabsf(rect->x + rect->width * 0.5f - center_x) <=
                native_rect.width * 0.02f &&
            fabsf(rect->y + rect->height - native_bottom) <=
                native_rect.height * 0.03f &&
            rect->y > best_y) {
            best_y = rect->y;
            close_button = (void *)walk.targets[index].identity;
        }
    }
    if (!close_button)
        return 0;
    (void)snap_invoke(state->owner,
                      state->component_trigger_mouse_click_method, close_button,
                      NULL, &ok);
    return ok;
}

/* Buttonless click-anywhere MessageBox (e.g. CharacterSheet stat
 * popups): the owner closes it from ParentPanel.OnMouseClick, which
 * TriggerMouseClick on the ParentPanel raises authentically with no
 * coordinates involved.  This bypasses the synthetic-pointer path,
 * whose activation context collapses after the opening click's
 * synthetic-mouse jump cleared managed UsingController. */
static int snap_messagebox_click_anywhere_parent(dfu_ui_snap *state,
                                                 void **panel_out)
{
    dfu_osk_ui_pointer_contract contract;
    dfu_ui_snap_rect usable;
    void *window = NULL;
    void *panel = NULL;
    int active = 0;
    int click_anywhere = 0;

    if (!state || !panel_out || !state->controller_mode || !state->owner ||
        dfu_osk_is_visible(state->owner) ||
        !state->owner->api.object_get_class || !state->message_box_class ||
        !state->message_box_click_anywhere_field)
        return 0;
    if (!snap_get_navigation_contract(state, &contract) ||
        !snap_active_window(state, &contract, &window, &panel, &usable,
                            &active) ||
        !active || !window || !panel)
        return 0;
    if (state->owner->api.object_get_class(window) !=
        state->message_box_class)
        return 0;
    if (!snap_read_bool_field(state->owner, window,
                              state->message_box_click_anywhere_field,
                              &click_anywhere) ||
        !click_anywhere)
        return 0;
    *panel_out = panel;
    return 1;
}

int dfu_ui_snap_handle_confirmation_button(dfu_ui_snap *state,
                                           int yes_request, int down)
{
    unsigned mask;
    snap_confirmation_choices choices;
    int ok;

    if (!state || (yes_request != 0 && yes_request != 1))
        return 0;
    snap_observe_modal_window(state);
    mask = yes_request ? DFU_UI_SNAP_CONFIRMATION_A_MASK
                       : DFU_UI_SNAP_CONFIRMATION_B_MASK;
    if ((state->modal_blocked_mask & mask) != 0u) {
        if (!down) {
            /* One physical release retires every fence for this button. */
            state->modal_blocked_mask &= ~mask;
            state->confirmation_owned_mask &= ~mask;
            state->character_sheet_return_blocked_mask &= ~mask;
            if (yes_request && !state->modal_window)
                snap_diag_marker(state, "PARENT_A_FENCE_RELEASED", NULL);
        }
        return 1;
    }
    if ((state->confirmation_owned_mask & mask) != 0u) {
        if (!down) {
            state->modal_blocked_mask &= ~mask;
            state->confirmation_owned_mask &= ~mask;
            state->character_sheet_return_blocked_mask &= ~mask;
            if (yes_request && !state->modal_window)
                snap_diag_marker(state, "PARENT_A_FENCE_RELEASED", NULL);
        }
        return 1;
    }
    if (!down || !state->controller_mode || !state->owner ||
        dfu_osk_is_visible(state->owner))
        return 0;
    if (!snap_find_confirmation_choices(state, &choices)) {
        if (!yes_request && snap_slider_edit_cancel(state)) {
            state->confirmation_owned_mask |= mask;
            return 1;
        }
        if (!yes_request && snap_advanced_close_on_b(state)) {
            state->confirmation_owned_mask |= mask;
            return 1;
        }
        if (yes_request && state->component_trigger_mouse_click_method) {
            void *parent_panel = NULL;
            int ok;

            if (snap_messagebox_click_anywhere_parent(state,
                                                      &parent_panel) &&
                parent_panel) {
                state->confirmation_owned_mask |= mask;
                (void)snap_invoke(
                    state->owner, state->component_trigger_mouse_click_method,
                    parent_panel, NULL, &ok);
                if (!ok) {
                    state->confirmation_owned_mask &= ~mask;
                    return 0;
                }
                return 1;
            }
        }
        return 0;
    }

    /* A list activation can synchronously open a message box while the
     * native snap state still names the previous ListBox.  Rebase the generic
     * modal state to the newly visible owner before deciding whether the user
     * explicitly selected Yes/No. */
    if (state->active_window != choices.window) {
        snap_exit_list_mode(state);
        snap_clear_selection(state);
        state->active_window = choices.window;
    } else if (state->list_mode) {
        return 0;
    }
    if (snap_confirmation_choice_explicit(state, &choices))
        return 0;

    state->confirmation_owned_mask |= mask;
    (void)snap_invoke(
        state->owner, state->component_trigger_mouse_click_method,
        yes_request ? choices.yes_button : choices.no_button, NULL, &ok);
    if (!ok) {
        state->confirmation_owned_mask &= ~mask;
        return 0;
    }
    return 1;
}

int dfu_ui_snap_handle_a(dfu_ui_snap *state, int down)
{
    int activated;
    int fresh_window_press = 0;
#if DFU_UI_SNAP_PHASE45_STANDARD_LIST_RUNTIME == 1
    int standard_owner_active = 0;
    int active = 0;
#elif DFU_UI_SNAP_PHASE45_STANDARD_LIST_RUNTIME == 2 || \
    DFU_UI_SNAP_PHASE45_STANDARD_LIST_RUNTIME == 3
    int active = 0;
#endif
    void *window = NULL;
    void *panel = NULL;
    dfu_ui_snap_rect usable;
    dfu_osk_ui_pointer_contract contract;

    if (!state || !state->owner)
        return 0;

    /* A press may never activate a window that appeared during that same
     * press.  Opening the save/load window with A and letting the still-held
     * press fall into the new owner is exactly how a save auto-loaded. */
    if (state->controller_mode)
    {
        dfu_osk_ui_pointer_contract press_contract;
        dfu_ui_snap_rect press_usable;
        void *press_window = NULL;
        void *press_panel = NULL;
        int press_active = 0;
        int press_ok = 0;

        /* Only a press may read the owner window.  A release is processed on
         * the very first input pump, before the managed side exists, and
         * reflecting the top window there faults. */
        if (down)
            press_ok =
                snap_get_navigation_contract(state, &press_contract) &&
                snap_active_window(state, &press_contract, &press_window,
                                   &press_panel, &press_usable,
                                   &press_active) &&
                press_active && press_window;
        if (!down)
        {
            state->a_was_down = 0;
        }
        else if (!state->a_was_down)
        {
            /* First level of a new press: this is the window the player was
             * looking at when the button went down. */
            state->a_was_down = 1;
            state->a_press_window = press_ok ? press_window : NULL;
        }
        else if (press_ok && state->a_press_window != press_window)
        {
            /* The window changed while the button stayed down, so this press
             * is the one that opened it.  It may not activate that window. */
            fresh_window_press = 1;
        }
    }

#if DFU_UI_SNAP_PHASE45_STANDARD_LIST_RUNTIME == 2 || \
    DFU_UI_SNAP_PHASE45_STANDARD_LIST_RUNTIME == 3
    /* A is another explicit Candidate B/C admission edge. Do not call the
     * observer first: on a compatible picker exactly one owner is
     * allowed to claim this physical edge. */
    if (down && !state->list_a_owned && state->controller_mode &&
        !dfu_osk_is_visible(state->owner) &&
        state->owner->api.object_get_class &&
        snap_get_navigation_contract(state, &contract) &&
        snap_active_window(state, &contract, &window, &panel, &usable,
                           &active) &&
        active) {
        int standard_b_result;

        standard_b_result = snap_standard_list_b_admit(
            state, DFU_UI_SNAP_BUTTON_A, window, panel, &contract, &usable,
            1);
        if (standard_b_result == SNAP_STANDARD_LIST_B_NOT_PICKER) {
            snap_phase44_food_list_observe_window(state);
        } else if (standard_b_result == SNAP_STANDARD_LIST_B_FAIL_CLOSED) {
            snap_phase44_food_list_observe_window(state);
            if (state->standard_list_window != window ||
                !state->standard_listbox || state->standard_list_probe_armed) {
                state->standard_list_blocked_mask |=
                    1u << DFU_UI_SNAP_BUTTON_A;
                return 1;
            }
        } else if (!state->list_mode) {
            /* A valid but empty/all-disabled picker remains modal and waits
             * for a later explicit edge that can establish a real row. */
            state->standard_list_blocked_mask |=
                1u << DFU_UI_SNAP_BUTTON_A;
            return 1;
        }
    }
#elif DFU_UI_SNAP_PHASE45_STANDARD_LIST_RUNTIME == 1
    if (down)
        state->standard_list_probe_armed = 1;
    snap_standard_list_observe_window(state);
#elif DFU_UI_SNAP_PHASE45_STANDARD_LIST_RUNTIME == 0
    snap_phase44_food_list_observe_window(state);
#endif
    if ((state->standard_list_blocked_mask &
         (1u << DFU_UI_SNAP_BUTTON_A)) != 0u) {
        if (!down)
            state->standard_list_blocked_mask &=
                ~(1u << DFU_UI_SNAP_BUTTON_A);
        return 1;
    }
#if DFU_UI_SNAP_PHASE45_STANDARD_LIST_RUNTIME == 1
    if (state->controller_mode && !dfu_osk_is_visible(state->owner) &&
        state->owner->api.object_get_class &&
        snap_get_navigation_contract(state, &contract) &&
        snap_active_window(state, &contract, &window, &panel, &usable,
                           &active) &&
        active && window && state->list_picker_window_class &&
        state->owner->api.object_get_class(window) ==
            state->list_picker_window_class)
        standard_owner_active = 1;
    if (standard_owner_active && !state->standard_list_window) {
        /* A known standard picker with an unavailable common ListBox
         * contract must consume A without invoking a stale generic target. */
        return 1;
    }
    if (standard_owner_active && !state->standard_list_pointer_owned &&
        !state->list_mode) {
        /* A valid picker with no owner-selected row (empty/disabled list or
         * an in-progress rebuild) waits for a real D-pad edge to establish
         * first/last enabled selection.  A cannot invent that direction. */
        return 1;
    }
#endif
    if (snap_npc_choice_handle_a(state, down))
        return 1;
    if (!down && state->inventory_a_owned) {
        state->inventory_a_owned = 0;
        return 1;
    }
    if (state->inventory_selection_kind == SNAP_INVENTORY_SELECTION_EMPTY_ITEM) {
        /* Empty ItemListScroller cells are real reusable owner Buttons, but
         * ItemButton_OnClick returns before raising an item callback when the
         * live list has no item at that Tag.  Consume A here so the same
         * harmless no-op cannot fall through to gameplay or a stale pointer. */
        if (!down && state->inventory_a_owned) {
            state->inventory_a_owned = 0;
            return 1;
        }
        if (!down)
            return 0;
        snap_inventory_observe_window(state);
        if (!state->inventory_window)
            return 0;
        if (state->inventory_a_owned)
            return 1;
        state->inventory_a_owned = 1;
        if (!snap_owner_uses_controller_cursor(state)) {
            state->inventory_pointer_owned = 1;
            snap_clear_selection(state);
        }
        return 1;
    }
    if (state->inventory_selection_kind == SNAP_INVENTORY_SELECTION_ACTION) {
        void *button = NULL;
        dfu_ui_snap_rect button_rect;
        uintptr_t action_identity;
        int action_index;
        int ok;

        action_index = state->inventory_action_index;
        action_identity = state->selected_identity;
        snap_inventory_observe_window(state);
        if (state->inventory_window &&
            snap_inventory_window(state, &contract, &window, &panel,
                                  &usable) &&
            (action_index == 0 || action_index == 5)) {
            button = snap_inventory_button_from_field(
                state, window,
                state->inventory_action_button_fields[
                    action_index]);
            if (!button || !action_identity ||
                (uintptr_t)button != action_identity ||
                !snap_inventory_button_rect(state, button, &usable,
                                            &button_rect)) {
                snap_clear_selection(state);
                return 0;
            }
            if (!snap_owner_uses_controller_cursor(state)) {
                state->inventory_pointer_owned = 1;
                snap_clear_selection(state);
                return 0;
            }
            if (state->inventory_a_owned)
                return 1;
            state->inventory_a_owned = 1;
            (void)snap_invoke(
                state->owner,
                state->component_trigger_mouse_click_method, button,
                NULL, &ok);
            if (action_index == 5)
                (void)dfu_osk_focus_numeric_input_message_box(state->owner);
            snap_observe_modal_window(state);
            return 1;
    }
}

    /* Slider edit toggle, fenced per physical press: A is delivered at
     * level by both the edge event and the poll path, so without the owned
     * latch one tap would enter and instantly confirm.  The fence is
     * checked before the selected-slider test so the release is balanced
     * even if selection changed mid-hold. */
    if (state->slider_a_owned) {
        if (!down)
            state->slider_a_owned = 0;
        return 1;
    }
    if (down && state->selected_identity &&
        snap_component_is_slider(state, (void *)state->selected_identity)) {
        void *slider = (void *)state->selected_identity;
        dfu_osk_ui_pointer_contract slider_contract;
        dfu_ui_snap_rect slider_usable;
        void *slider_window = NULL;
        void *slider_panel = NULL;
        int slider_active = 0;

        state->slider_a_owned = 1;
        if (fresh_window_press || !state->controller_mode ||
            dfu_osk_is_visible(state->owner) ||
            !snap_get_navigation_contract(state, &slider_contract) ||
            !snap_active_window(state, &slider_contract, &slider_window,
                                &slider_panel, &slider_usable,
                                &slider_active) ||
            !slider_active ||
            !snap_wizard_controls_window_is(state, slider_window))
            return 1;
        if (state->slider_edit_active &&
            state->slider_edit_component == slider) {
            snap_slider_edit_end(state);
            (void)snap_park_slider_thumb(state, slider);
            return 1;
        }
        if (!state->slider_edit_active &&
            snap_read_i32(state->owner, state->slider_get_value_method, slider,
                          &state->slider_edit_saved_value)) {
            state->slider_edit_active = 1;
            state->slider_edit_component = slider;
            snap_slider_edit_apply_highlight(state, slider);
            (void)snap_park_slider_thumb(state, slider);
        }
        return 1;
    }
    if (down && !fresh_window_press && state->setup_wizard_window &&
        !state->setup_wizard_pointer_owned &&
        (state->setup_wizard_focus == 0 || state->setup_wizard_focus == 1) &&
        state->selected_is_list_row &&
        (state->selected_listbox ==
             state->setup_wizard_resolution_listbox ||
         state->selected_listbox == state->setup_wizard_quality_listbox)) {
        state->list_a_owned = 1;
        return 1;
    }
    /* A is an explicit admission edge for a window whose panel exposes
     * exactly one ListBox.  Without this, the first A on a freshly opened
     * save/load window falls through the non-list path and does nothing. */
    if (down && !fresh_window_press && !state->list_mode &&
        state->controller_mode &&
        state->owner && !dfu_osk_is_visible(state->owner)) {
        dfu_osk_ui_pointer_contract adopt_contract;
        dfu_ui_snap_rect adopt_usable;
        void *adopt_window = NULL;
        void *adopt_panel = NULL;
        void *adopt_listbox = NULL;
        snap_walk adopt_walk;
        int adopt_active = 0;
        int pointer_on_row = 0;

        if (snap_get_navigation_contract(state, &adopt_contract) &&
            snap_active_window(state, &adopt_contract, &adopt_window,
                               &adopt_panel, &adopt_usable, &adopt_active) &&
            adopt_active && adopt_window) {
            memset(&adopt_walk, 0, sizeof(adopt_walk));
            snap_collect_panel(state, adopt_panel, &adopt_usable, 0,
                               &adopt_walk);
            /* A is the owner's click.  If the player parked the visible cursor
             * on a row, that click must select and activate THAT row - not the
             * row the owner happened to highlight when the window opened. */
            for (size_t row = 0; row < adopt_walk.target_count; ++row) {
                if (adopt_walk.metadata[row].is_list_row &&
                    snap_pointer_in_rect(&adopt_contract,
                                         &adopt_walk.targets[row].rect)) {
                    pointer_on_row = 1;
                    break;
                }
            }
            if (!pointer_on_row)
                (void)snap_single_list_admit(state, adopt_window, adopt_panel,
                                             &adopt_contract, &adopt_usable,
                                             &adopt_walk, 0, 0,
                                             &adopt_listbox);
        }
    }
    if (state->controller_mode)
        snap_class_observe_window(state);
    if (state->class_window && !state->class_pointer_owned &&
        !state->modal_window && !state->class_a_armed) {
        if (!down) {
            /* This is the real polled A-up level.  Let the ordinary input
             * route also see this first release so it can balance any pointer
             * activation issued by the window that opened the class list. */
            state->class_a_armed = 1;
            state->list_a_owned = 0;
            return 0;
        }
        /* A was already held when this exact class owner became active.
         * Consume every carried down level without invoking or synthesizing
         * anything; only a later real release can arm the next press. */
        return 1;
    }
    if (!down) {
        if (!state->list_mode)
            return 0;
        state->list_a_owned = 0;
        return 1;
    }
    if (!state->list_mode) {
        /* Initial talk entry has an owner-selected topic but no native snap
         * row yet.  Establish the exact owner row before the normal A path
         * can synthesize a pointer click at the stale cursor location. */
        snap_conversation_observe_window(state);
        if (!snap_conversation_is_active(state) ||
            !snap_prepare_conversation_topic_for_a(state))
            return 0;
    } else if (snap_conversation_is_active(state) &&
               state->selected_is_list_row &&
               !snap_owner_uses_controller_cursor(state)) {
        /* Managed mouse movement can relinquish controller ownership without
         * passing through the native axis callback.  Keep pointer A
         * authoritative in that case, but only for the active talk row. */
        state->conversation_pointer_owned = 1;
        snap_exit_list_mode(state);
        snap_clear_selection(state);
        return 0;
    }
    if (!state->list_mode)
        return 0;
    if (fresh_window_press)
    {
        /* The window appeared during this very press; it has no row the player
         * could have chosen yet.  Let the owner's own handling see the edge
         * instead of activating a row behind the opening press. */
        return 0;
    }
    if (state->list_a_owned)
        return 1;
    state->list_a_owned = 1;
#if DFU_UI_SNAP_PHASE45_STANDARD_LIST_RUNTIME == 2 || \
    DFU_UI_SNAP_PHASE45_STANDARD_LIST_RUNTIME == 3
    if (state->standard_list_probe_armed)
        snap_standard_list_b_marker(state, DFU_UI_SNAP_BUTTON_A,
                                    "ACTIVATION_BEGIN", "begin");
#endif
    activated = dfu_ui_snap_activate_current(state);
#if DFU_UI_SNAP_PHASE45_STANDARD_LIST_RUNTIME == 2 || \
    DFU_UI_SNAP_PHASE45_STANDARD_LIST_RUNTIME == 3
    if (state->standard_list_probe_armed)
        snap_standard_list_b_marker(
            state, DFU_UI_SNAP_BUTTON_A,
            activated ? "ACTIVATION_OK" : "ACTIVATION_FAIL",
            activated ? "ok" : "fail");
#endif
    snap_observe_modal_window(state);
    /* A same-window owner rebuild can re-enter list mode and clear the edge
     * flag while it rebases.  Keep the physical A edge fenced until release. */
    if (activated && state->list_mode)
        state->list_a_owned = 1;
    return 1;
}
