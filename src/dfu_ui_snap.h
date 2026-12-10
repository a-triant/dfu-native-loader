/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef DFU_UI_SNAP_H
#define DFU_UI_SNAP_H

#include "dfu_osk.h"
#include "dfu_ui_snap_geometry.h"

#include <stdint.h>

#define DFU_UI_SNAP_MAX_TARGETS 256u

/* Logical controller indices shared with the native SDL input contract.  The
 * conversation, inventory, and merchant owners consume only these four
 * shoulder controls while their exact owner window is the active TopWindow.
 * These values are also the bit positions of the held-level mask that
 * dfu_ui_snap_note_button_state() maintains, so they must match the pinned
 * dfu_graphics button enum exactly: 6..9 are Back/Start/L3/R3 there, and the
 * D-pad is 10..13. */
#define DFU_UI_SNAP_BUTTON_A 0u
#define DFU_UI_SNAP_BUTTON_B 1u
#define DFU_UI_SNAP_BUTTON_X 2u
#define DFU_UI_SNAP_BUTTON_Y 3u
#define DFU_UI_SNAP_BUTTON_L1 4u
#define DFU_UI_SNAP_BUTTON_R1 5u
#define DFU_UI_SNAP_BUTTON_START 7u
#define DFU_UI_SNAP_BUTTON_UP 10u
#define DFU_UI_SNAP_BUTTON_DOWN 11u
#define DFU_UI_SNAP_BUTTON_LEFT 12u
#define DFU_UI_SNAP_BUTTON_RIGHT 13u
#define DFU_UI_SNAP_BUTTON_L2 14u
#define DFU_UI_SNAP_BUTTON_R2 15u

/* The single definition of a D-pad direction's held-level bit.  Every fence,
 * carried-level and navigation mask that is compared against the held-level
 * mask must be built from this: a mask built from 1u << direction selects
 * A..Y instead of the D-pad. */
#define DFU_UI_SNAP_DIRECTION_BIT(direction) \
    (1u << (DFU_UI_SNAP_BUTTON_UP + (unsigned)(direction)))
#define DFU_UI_SNAP_DIRECTION_MASK \
    (DFU_UI_SNAP_DIRECTION_BIT(DFU_UI_SNAP_UP) | \
     DFU_UI_SNAP_DIRECTION_BIT(DFU_UI_SNAP_DOWN) | \
     DFU_UI_SNAP_DIRECTION_BIT(DFU_UI_SNAP_LEFT) | \
     DFU_UI_SNAP_DIRECTION_BIT(DFU_UI_SNAP_RIGHT))

#define DFU_UI_SNAP_AXIS_RIGHT_X 2u
#define DFU_UI_SNAP_AXIS_RIGHT_Y 3u

#define DFU_UI_SNAP_INVENTORY_CATEGORY_COUNT 4u
#define DFU_UI_SNAP_INVENTORY_ACTION_COUNT 6u
#define DFU_UI_SNAP_NPC_CHOICE_OWNER_COUNT 5u

/* Exact libil2cpp entry contracts for the owner hooks used by controller UI
 * arbitration.  This metadata is available to host release-gate tests too. */
typedef struct dfu_ui_snap_owner_hook_profile_info {
    const char *build_id;
    uint64_t on_gui_vma;
    uint64_t listbox_draw_vma;
    uint32_t on_gui_stack_frame_size;
    unsigned char on_gui_guard[4];
    unsigned char listbox_draw_guard[4];
} dfu_ui_snap_owner_hook_profile_info;

int dfu_ui_snap_owner_hook_profile_lookup(
    const char *build_id, dfu_ui_snap_owner_hook_profile_info *profile_out);
int dfu_ui_snap_owner_hooks_are_armed(int require_on_gui);

typedef struct dfu_ui_snap {
    dfu_osk *owner;
    void *panel_class;
    void *button_class;
    void *checkbox_class;
    void *horizontal_slider_class;
    void *listbox_class;
    void *class_select_window_class;
    void *class_questions_window_class;
    void *character_sheet_window_class;
    void *spellbook_window_class;
    void *spellbook_up_field;
    void *spellbook_down_field;
    void *spellbook_listbox_field;
    void *save_window_class;
    void *save_listbox_field;
    void *setup_wizard_window_class;
    void *advanced_settings_window_class;
    void *setup_wizard_resolution_list_field;
    void *setup_wizard_quality_list_field;
    void *setup_wizard_test_button_field;
    void *talk_topic_listbox_field;
    void *talk_conversation_listbox_field;
    unsigned spellbook_shoulder_owned;
    void *message_box_class;
    void *race_select_window_class;
    void *hud_window_class;
    int32_t race_select_current_id;
    float race_select_parked_x;
    float race_select_parked_y;
    int race_select_parked_valid;
    void *message_box_click_anywhere_field;
    void *vid_player_window_class;
    void *talk_window_class;
    void *automap_window_class;
    void *automap_exterior_window_class;
    void *travel_map_window_class;
    void *component_class;
    void *collection_class;
    void *parent_panel_method;
    void *window_enabled_method;
    void *panel_components_method;
    void *collection_count_method;
    void *collection_item_method;
    void *component_enabled_method;
    void *component_rectangle_method;
    void *component_position_method;
    void *component_size_method;
    void *component_scale_method;
    void *component_name_method;
    void *component_mouse_over_bg_get_method;
    void *component_mouse_over_bg_set_method;
    void *listbox_list_items_method;
    void *listbox_scroll_index_method;
    void *listbox_scroll_up_method;
    void *listbox_scroll_down_method;
    void *listbox_rows_displayed_method;
    void *listbox_row_spacing_method;
    void *listbox_font_method;
    void *listbox_selected_index_method;
    void *listbox_select_index_method;
    void *listbox_select_previous_method;
    void *listbox_select_next_method;
    void *listbox_use_selected_item_method;
    void *listbox_vertical_scroll_mode_field;
    void *listbox_highlighted_index_field;
    void *talk_selected_option_field;
    void *talk_selected_category_field;
    void *talk_selected_tone_field;
    void *talk_tone_button_fields[3];
    void *inventory_window_class;
    void *inventory_selected_tab_field;
    void *inventory_selected_action_field;
    void *inventory_select_action_method;
    void *inventory_item_scroller_class;
    void *inventory_local_scroller_field;
    void *inventory_item_scroller_items_field;
    void *inventory_category_button_fields[
        DFU_UI_SNAP_INVENTORY_CATEGORY_COUNT];
    void *inventory_action_button_fields[DFU_UI_SNAP_INVENTORY_ACTION_COUNT];
    /* ItemMaker is not an InventoryWindow subclass, but the pinned owner
     * exposes the same four TabPages and one ItemListScroller.  Keep its
     * exact contract separate so unrelated PopupWindow owners cannot enter
     * the generic category path. */
    void *item_maker_window_class;
    void *item_maker_selected_tab_field;
    void *item_maker_select_tab_method;
    void *item_maker_item_scroller_field;
    void *item_maker_category_button_fields[
        DFU_UI_SNAP_INVENTORY_CATEGORY_COUNT];
    /* DaggerfallTradeWindow derives from DaggerfallInventoryWindow, but each
     * merchant WindowMode owns a distinct lower action contract.  WindowMode
     * is read through the exact managed property getter so merchant modes
     * share only the proven inherited tab boundary. */
    void *trade_window_class;
    void *trade_window_mode_method;
    void *trade_select_button_field;
    void *trade_steal_button_field;
    void *trade_mode_action_button_field;
    void *trade_clear_button_field;
    void *trade_window;
    int trade_mode;
    int trade_mode_valid;
    unsigned trade_level_mask;
    unsigned trade_owned_mask;
    /* These five exact owner classes all expose an ordinary talkButton.  The
     * first four are the common NPC action/service boundary used by the
     * physically observed merchant, tavern, and guild menus.  Witches keeps
     * its own owner-specific service classification because Summon and Quest
     * are not the same qualified service contract. */
    void *npc_choice_window_classes[DFU_UI_SNAP_NPC_CHOICE_OWNER_COUNT];
    void *npc_choice_talk_button_fields[DFU_UI_SNAP_NPC_CHOICE_OWNER_COUNT];
    void *npc_choice_window;
    void *npc_choice_talk_button;
    int npc_choice_owner_index;
    int npc_choice_pointer_owned;
    int npc_choice_default_armed;
    int npc_choice_a_owned;
    unsigned npc_choice_blocked_mask;
    unsigned npc_choice_blocked_dpad_mask;
    uintptr_t npc_choice_saved_identity;
    int npc_choice_child_seen;
    int npc_choice_room_focus_done;
    void *tavern_window_class;
    void *tavern_room_button_field;
    void *tavern_food_button_field;
    /* The standard DaggerfallListPickerWindow contract.  This is deliberately
     * owner-family state rather than Tavern/FOOD state: every exact base
     * picker uses the same ListBox.SelectedIndex/SelectNext/SelectPrevious/
     * UseSelectedItem boundary, while custom multi-list owners remain on
     * their audited paths. */
    void *list_picker_window_class;
    void *list_picker_listbox_field;
    void *popup_previous_window_method;
    void *standard_list_window;
    void *standard_listbox;
    void *standard_list_parent;
    unsigned standard_list_blocked_mask;
    int standard_list_pointer_owned;
    int standard_list_needs_direction;
    /* Candidates A/B/C keep this bit in the existing layout. In the original
     * test mode it arms the optional observer; Candidates B/C use it
     * only after an explicit exact-picker admission and never set it from
     * owner OnGUI, tick polling, cursor movement, or passive button levels. */
    int standard_list_probe_armed;
    /* A window whose live panel exposes exactly one ListBox, and which has no
     * dedicated owner arbitration of its own, is list-first: the owner
     * SelectedIndex row is adopted on entry, D-pad UP/DOWN stay inside the
     * list, and the selection is revealed before row geometry is collected
     * again.  Exact owner classes rejected by snap_window_has_dedicated_owner()
     * never enter this path.  pointer_owned is the analog/mouse handoff
     * latch. */
    void *single_list_window;
    void *single_list_listbox;
    int single_list_pointer_owned;
    /* Setup Wizard Resolution stage dual-list surface, scoped to the exact
     * wizard class.  Focus is 0=resolution list, 1=quality list, 2=test
     * button, -1=none. */
    void *setup_wizard_window;
    void *setup_wizard_resolution_listbox;
    void *setup_wizard_quality_listbox;
    void *setup_wizard_test_button;
    int setup_wizard_focus;
    int setup_wizard_pointer_owned;
    void *setup_wizard_last_identity;
    void *slider_edit_component;
    int32_t slider_edit_saved_value;
    int slider_edit_active;
    int slider_a_owned;
    float slider_edit_saved_color[4];
    int slider_edit_saved_color_valid;
    int slider_edit_highlight_applied;
    void *slider_scroll_field;
    void *slider_total_field;
    void *slider_display_field;
    /* Window that was on top when the current A press started.  A press that
     * outlives its window (and lands in a window opened by that same press)
     * must not activate a row there. */
    void *a_press_window;
    int a_was_down;
    void *automap_move_forward_method;
    void *automap_move_backward_method;
    void *automap_move_left_method;
    void *automap_move_right_method;
    void *automap_rotate_left_method;
    void *automap_rotate_right_method;
    void *automap_zoom_in_method;
    void *automap_zoom_out_method;
    void *automap_exterior_move_forward_method;
    void *automap_exterior_move_backward_method;
    void *automap_exterior_move_left_method;
    void *automap_exterior_move_right_method;
    void *automap_exterior_rotate_left_method;
    void *automap_exterior_rotate_right_method;
    void *automap_exterior_zoom_in_method;
    void *automap_exterior_zoom_out_method;
    void *automap_close_window_method;
    void *travel_map_zoom_field;
    void *travel_map_selected_region_field;
    void *travel_map_index_field;
    void *travel_filter_dungeons_field;
    void *travel_filter_temples_field;
    void *travel_filter_homes_field;
    void *travel_filter_towns_field;
    void *travel_identifying_field;
    void *travel_finding_location_field;
    void *travel_zoom_offset_field;
    void *travel_zoomfactor_field;
    void *travel_reveal_field;
    void *game_manager_class;
    void *game_manager_instance_method;
    void *game_manager_player_gps_method;
    void *player_gps_class;
    void *player_gps_has_discovered_method;
    void *fast_travel_popup_class;
    void *fast_travel_begin_method;
    void *component_tag_method;
    void *component_trigger_mouse_click_method;
    void *slider_get_value_method;
    void *slider_set_value_method;
    void *cursor_visible_field;
    void *cursor_position_field;
    void *cursor_rect_field;
    void *cursor_width_field;
    void *cursor_height_field;
    void *cursor_using_controller_field;
    void *cursor_grant_field;
    void *component_mouse_over_field;
    void *component_left_mouse_was_held_down_field;
    uint32_t cursor_position_offset;
    uint32_t cursor_rect_offset;
    uint32_t cursor_width_offset;
    uint32_t cursor_height_offset;
    uint32_t cursor_using_controller_offset;
    uint32_t cursor_visible_offset;
    uint32_t cursor_grant_offset;
    uint32_t component_mouse_over_offset;
    uint32_t component_left_mouse_was_held_down_offset;
    uint32_t listbox_highlighted_index_offset;
    int cursor_offsets_valid;
    int cursor_visible_offset_valid;
    int cursor_grant_offset_valid;
    /* The pointer is the active indicator unless a list owns navigation.
     * Set by real stick movement, cleared by every D-pad press and by list
     * entry; the published grant is this latch OR "no list owns the UI". */
    int cursor_pointer_latched;
    int component_pointer_state_offsets_valid;
    int listbox_highlighted_index_offset_valid;
    int controller_mode;
    void *active_window;
    /* Top window is a pointer-free list surface (spell book, save/load, talk):
     * the selected row is the indicator, so no inherited pointer is drawn. */
    void *pointer_free_window;
    /* Top window never takes a pointer at all (video playback, buttonless
     * click-anywhere message box): the grant stays 0 even after real stick
     * movement, unlike list surfaces where the stick reclaims the pointer. */
    int pointer_force_hidden;
    /* Top window is the VID player.  The input bridge flushes latched guest
     * keys once when this falls, so a release swallowed during playback
     * cannot ride into gameplay. */
    int vid_player_active;
    int inventory_owner_kind;
    void *class_window;
    /* DaggerfallCharacterSheetWindow is a persistent parent window.  Keep a
     * scoped semantic Button identity while a pushed child owns TopWindow;
     * this never stores or restores cursor coordinates. */
    void *character_sheet_window;
    uintptr_t character_sheet_selected_identity;
    int character_sheet_selection_valid;
    int character_sheet_session_active;
    int character_sheet_session_window_count;
    int character_sheet_session_window_count_valid;
    int character_sheet_child_active;
    int character_sheet_return_pending;
    unsigned character_sheet_return_blocked_mask;
    int class_pointer_owned;
    int class_a_armed;
    uintptr_t selected_identity;
    void *selected_listbox;
    int32_t selected_list_index;
    int selected_is_list_row;
    int list_mode;
    int list_cursor_visible_saved;
    int list_cursor_visible_saved_valid;
    /* ConsoleUI owns the same InputManager cursor used by normal DaggerfallUI
     * menus.  Keep a separate exact visibility save so console/OSK lifetime
     * cannot disturb the existing ListBox cursor policy. */
    void *console_cursor_input_manager;
    int console_cursor_visible_saved;
    int console_cursor_visible_saved_valid;
    int console_cursor_hidden;
    int list_a_owned;
    unsigned confirmation_owned_mask;
    unsigned input_down_mask;
    unsigned modal_blocked_mask;
    void *modal_window;
    int pointer_stale_for_new_modal;
    float modal_entry_pointer_x;
    float modal_entry_pointer_y;
    int modal_entry_pointer_valid;
    /* A controller cursor position is inherited across TopWindow changes.
     * Keep this transition record separate from the qualified MessageBox
     * button/coordinate fence: while it is dormant, both the managed cursor
     * renderer and the optional native overlay remain hidden until a genuine
     * cursor movement hands pointer ownership back. */
    void *pointer_transition_window;
    void *pointer_transition_listbox;
    void *pointer_transition_input_manager;
    int pointer_transition_dormant;
    int pointer_transition_visible_saved;
    int pointer_transition_visible_saved_valid;
    /* Managed cursor movement while a latch is active: the transition and
     * hover gates must retire on any genuine pointer movement, not only on the
     * native left-stick axis callback.  The last observed managed position is
     * kept so a stationary pointer does not release anything. */
    float pointer_last_seen_x;
    float pointer_last_seen_y;
    int pointer_last_seen_valid;
    /* The hover clear is needed once per rendered frame: BaseScreenComponent
     * Update re-enters hover from MousePosition before the first OnGUI of the
     * frame, and no Update runs between that frame's OnGUI events. */
    unsigned pointer_walk_generation;
    unsigned pointer_walk_done_generation;
    void *pointer_walk_panel;
    unsigned pointer_walk_runs;
    /* BaseScreenComponent.Update() uses InputManager.MousePosition as its
     * hover authority even when InputManager.CursorVisible is false.  Keep a
     * shared suppression latch for the controller-owned, cursor-hidden
     * boundary so all active guest components are arbitrated together. */
    int pointer_hover_suppressed;
    void *pointer_hover_window;
    void *pointer_hover_input_manager;
    float selected_cursor_x;
    float selected_cursor_y;
    unsigned owned_dpad_mask;
    /* Conversation shoulder ownership is separate from normal modal and
     * D-pad ownership.  The bit values are the logical button indices above,
     * allowing digital L1/R1 and trigger-derived L2/R2 levels to share one
     * edge/release fence. */
    unsigned conversation_level_mask;
    unsigned conversation_owned_mask;
    void *conversation_window;
    int conversation_left_index;
    int conversation_left_index_valid;
    /* Conversation list ownership is explicit so a stale owner hover cannot
     * take the first A edge before native snap has been initialized. */
    int conversation_controller_selection_valid;
    int conversation_pointer_owned;
    /* Inventory shoulder ownership is separate from conversation ownership.
     * Info/Equip/Remove/Use persist only in the owner's selectedActionMode.
     * The native action index exists solely while Wagon or Gold is the
     * short-lived exceptional Button target awaiting A or another shoulder. */
    unsigned inventory_level_mask;
    unsigned inventory_owned_mask;
    void *inventory_window;
    int inventory_category_index;
    int inventory_category_index_valid;
    int inventory_action_index;
    int inventory_action_index_valid;
    int inventory_selection_kind;
    int inventory_pointer_owned;
    int inventory_a_owned;
    int repeat_active;
    int repeat_dispatch;
    int repeat_class_owned;
    dfu_ui_snap_direction repeat_direction;
    uint64_t repeat_next_ns;
    /* Automap owns the right stick and the four scoped shoulder actions only
     * while one of the two exact owner windows is the active TopWindow. */
    void *automap_window;
    unsigned automap_level_mask;
    unsigned automap_owned_mask;
    float automap_right_x;
    float automap_right_y;
    unsigned automap_right_actions;
    unsigned automap_button_actions;
    /* Travel Map keeps the owner cursor path intact, but while its exact
     * private zoom state is active the right stick is temporarily presented as
     * additional Axis1/Axis2 movement and the existing Shift pan boundary is
     * held through the R1 semantic.  This state is cleared on owner, zoom,
     * region, and map-index transitions. */
    void *travel_map_window;
    int travel_map_zoomed;
    int32_t travel_map_selected_region;
    int32_t travel_map_index;
    float travel_map_right_x;
    float travel_map_right_y;
    int travel_map_right_fenced;
    unsigned travel_map_right_neutral_mask;
    int32_t travel_map_current_region;
    float travel_map_parked_x;
    float travel_map_parked_y;
    int travel_map_parked_valid;
    int32_t travel_region_current_pixel_id;
    int32_t travel_region_parked_region;
    int32_t travel_region_parked_map_index;
    float travel_region_parked_x;
    float travel_region_parked_y;
    int travel_region_parked_valid;
    float travel_region_parked_zoom_x;
    float travel_region_parked_zoom_y;
    int travel_region_parked_zoomed;
    void *travel_player_gps;
    unsigned travelmap_button_level_mask;
    unsigned travelmap_button_owned_mask;
    /* Fast Travel opens directly after the Travel Map destination decision.
     * Keep its default-BEGIN convenience separate from generic snap state so
     * normal pointer/button behavior remains authoritative after navigation. */
    void *fast_travel_window;
    int fast_travel_begin_armed;
    int fast_travel_begin_release_fenced;
    int fast_travel_begin_a_owned;
    unsigned fast_travel_dpad_fenced_mask;
    unsigned fast_travel_stick_level_mask;
    unsigned fast_travel_stick_fenced_mask;
    /* The owner can rewrite cursorVisible and the cursor rectangle during the
     * managed frame between native input polling and InputManager.OnGUI().
     * Keep the last verified owner cursor so the live OnGUI boundary can
     * restore the same logical pointer without re-discovering the row. */
    void *live_input_manager;
    float live_cursor_x;
    float live_cursor_y;
    float live_cursor_rect_x;
    float live_cursor_rect_y;
    float live_cursor_rect_width;
    float live_cursor_rect_height;
    int live_cursor_valid;
    unsigned resolve_attempts;
    unsigned diagnostics_count;
    int configured;
} dfu_ui_snap;

void dfu_ui_snap_init(dfu_ui_snap *state);
void dfu_ui_snap_bind(dfu_ui_snap *state, dfu_osk *owner);
void dfu_ui_snap_reset(dfu_ui_snap *state);
void dfu_ui_snap_cancel_modal(dfu_ui_snap *state);
/* Record the current logical button level and fence any button that was
 * already down when the owner entered a new modal window. */
void dfu_ui_snap_note_button_state(dfu_ui_snap *state, unsigned button,
                                   int down);
/* Consume a button level fenced at modal entry, including its release. */
int dfu_ui_snap_consume_modal_button(dfu_ui_snap *state, unsigned button,
                                     int down);
void dfu_ui_snap_note_cursor_moved(dfu_ui_snap *state);
/* Record a genuine native controller-cursor movement before the managed
 * InputManager has necessarily updated its coordinates. */
void dfu_ui_snap_note_cursor_input_moved(dfu_ui_snap *state);
int dfu_ui_snap_controller_cursor_dormant(const dfu_ui_snap *state);
int dfu_ui_snap_vid_player_active(const dfu_ui_snap *state);
void dfu_ui_snap_set_controller_mode(dfu_ui_snap *state, int enabled);

/* Install the exact owner-build ListBox.Draw and InputManager.OnGUI hooks
 * before guest W^X finalization.  Unsupported owner builds fail closed and
 * leave snap navigation available without the late owner correction. */
nxloader_result dfu_ui_snap_arm(const char *module_path,
                                nxloader_module *module);

/* Install only the exact owner ListBox.Draw correction.  This is used when
 * the read-only input observation probe owns InputManager.OnGUI. */
nxloader_result dfu_ui_snap_arm_listbox_draw(const char *module_path,
                                             nxloader_module *module);

/* Called at the live owner InputManager.OnGUI entry.  It is intentionally
 * harmless when list mode is inactive. */
void dfu_ui_snap_owner_on_gui(void *input_manager);

/* Called at each host swap.  The per-frame hover clear is deduplicated to one
 * walk per rendered frame; OnGUI events within a frame cannot observe a new
 * Update re-hover. */
void dfu_ui_snap_note_frame_boundary(dfu_ui_snap *state);

/* Called at the exact owner ListBox.Draw entry.  The callback clears
 * transition-stale hover for an exact picker and the established hover state
 * for the ListBox currently owned by D-pad list mode. */
void dfu_ui_snap_owner_listbox_draw(void *listbox);

/* Advance one bounded held-D-pad repeat step when its deadline is due. */
void dfu_ui_snap_tick(dfu_ui_snap *state, uint64_t now_ns);

/* Advance the D-pad repeat on every input poll, while advancing the
 * frame-held Automap actions only on the one pre-render poll belonging to a
 * guest frame.  The two-pump render loop otherwise polls input twice around
 * each nativeRender call.  The public two-argument helper remains a
 * standalone/test tick with Automap advancement enabled. */
void dfu_ui_snap_tick_frame(dfu_ui_snap *state, uint64_t now_ns,
                            int automap_update_due);

/* Return non-zero when the D-pad edge is owned by snap navigation. */
int dfu_ui_snap_handle_button(dfu_ui_snap *state,
                              dfu_ui_snap_direction direction, int down);

/* Consume one L1/R1/L2/R2 edge only while the exact owner conversation window
 * is active.  L1/R1 are delivered as digital logical buttons; L2/R2 may be
 * delivered as trigger axes and therefore use this same boundary. */
int dfu_ui_snap_handle_conversation_button(dfu_ui_snap *state,
                                           unsigned button, int down);

/* Consume one L1/L2 category or R1/R2 action edge only while the exact owner
 * DaggerfallInventoryWindow is active.  Category shoulders invoke the
 * owner's category Button callback.  Persistent Info/Equip/Remove/Use action
 * transitions invoke SelectActionMode directly without entering Button click
 * machinery; Wagon/Gold retain their existing short-lived modal/A boundary. */
int dfu_ui_snap_handle_inventory_button(dfu_ui_snap *state,
                                        unsigned button, int down);

/* Consume one L1/L2 inherited trade-tab or R1/R2 mode action edge only while
 * the exact DaggerfallTradeWindow is active in a qualified WindowMode.  BUY
 * maps R1/R2 to modeActionButton/stealButton; IDENTIFY maps them to
 * clearButton/modeActionButton; SELL and REPAIR retain their existing
 * clearButton/modeActionButton contract.  All actions use the owner Button
 * TriggerMouseClick path; no pointer coordinates or trade state are
 * synthesized here. */
int dfu_ui_snap_handle_trade_button(dfu_ui_snap *state, unsigned button,
                                    int down);

/* Press the exact spell book UP/DOWN sort buttons from L1/R1 while
 * DaggerfallSpellBookWindow is TopWindow; every other window keeps the stock
 * shoulder functions. */
int dfu_ui_snap_handle_spellbook_shoulder(dfu_ui_snap *state, int up, int down);

/* Consume right-stick axes only while an exact interior or exterior Automap
 * owner is active.  Values use the normalized SDL/Unity convention: negative
 * Y is up.  No cursor or pointer state is touched by this route. */
int dfu_ui_snap_handle_automap_axis(dfu_ui_snap *state, unsigned axis,
                                    float normalized);

/* Consume Automap B/L1/L2/R1/R2 edges only while an exact Automap owner is
 * active.  The owner action methods are invoked directly; no pointer click or
 * custom map transform is synthesized. */
int dfu_ui_snap_handle_automap_button(dfu_ui_snap *state, unsigned button,
                                      int down);

/* Consume right-stick axes only while the exact owner Travel Map window is
 * zoomed into a selected region.  The values are exposed for the graphics
 * input bridge to add to the existing left-stick cursor axes; this function
 * never writes InputManager cursor fields directly. */
int dfu_ui_snap_handle_travel_map_axis(dfu_ui_snap *state, unsigned axis,
                                       float normalized);

/* Observe controller navigation at the exact Fast Travel owner boundary.
 * Left Axis1/Axis2 movement is the only stick navigation path used by this
 * owner in the audited build; the first displaced sample after neutral is
 * deliberate, while displacement carried into owner entry is fenced. */
void dfu_ui_snap_note_fast_travel_axis(dfu_ui_snap *state, unsigned axis,
                                       float normalized);

/* Consume only the scoped Fast Travel A edge or a stale carried D-pad level.
 * A invokes the resolved owner BeginButtonOnClickHandler directly while the
 * fresh-window default remains armed; all later A/D-pad behavior falls back
 * to the established normal UI path. */
int dfu_ui_snap_handle_fast_travel_a(dfu_ui_snap *state, int down);
int dfu_ui_snap_handle_fast_travel_button(dfu_ui_snap *state,
                                          unsigned direction, int down);

/* Return whether the exact Fast Travel owner is active with its default
 * shortcut still armed.  The release fence may still require a real A-up. */
int dfu_ui_snap_fast_travel_begin_armed(const dfu_ui_snap *state);

/* Return the currently observed exact Travel Map zoom state and the
 * right-stick cursor contribution.  Pan is requested through the same lower
 * owner semantic as L1/R1 (the Shift key condition in Update()). */
int dfu_ui_snap_travel_map_zoomed(const dfu_ui_snap *state);
int dfu_ui_snap_get_live_cursor(const dfu_ui_snap *state, float *x, float *y,
                                int *surface_width, int *surface_height);
int dfu_ui_snap_handle_travelmap_button(dfu_ui_snap *state, unsigned button,
                                        int down);
int dfu_ui_snap_travel_map_pan_requested(const dfu_ui_snap *state);
float dfu_ui_snap_travel_map_cursor_axis(const dfu_ui_snap *state,
                                         unsigned axis);

/* Complete the owner ListBox activation path for a snapped row.  This calls
 * the owner's UseSelectedItem method for the verified logical row; it never
 * invokes a managed callback directly. */
int dfu_ui_snap_activate_current(dfu_ui_snap *state);

/* Consume A while generic ListBox list mode is active. */
int dfu_ui_snap_handle_a(dfu_ui_snap *state, int down);
int dfu_ui_snap_owner_a_is_key(dfu_ui_snap *state);

/* Preserve the qualified generic MessageBox path: an A/B edge selects the
 * exact owner Button identified by its existing Yes/No tags, while explicit
 * pointer/controller selection remains authoritative. */
int dfu_ui_snap_handle_confirmation_button(dfu_ui_snap *state,
                                           int yes_request, int down);

#endif /* DFU_UI_SNAP_H */
