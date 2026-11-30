/* SPDX-License-Identifier: GPL-3.0-or-later */

#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif

#include "dfu_managed_startup_probe.h"

#include "dfu_diagnostics.h"
#include "dfu_loader.h"

#include <inttypes.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/syscall.h>
#include <sys/types.h>
#include <sys/uio.h>
#include <time.h>
#include <unistd.h>
#include <stdint.h>

#define DFU_MANAGED_STARTUP_PROBE_BUILD_ID \
    "cc72326dbdd256d9043b0690a3da85eea77f0cda"
#define DFU_MANAGED_STARTUP_PROBE_MAX_RECORDS UINT32_C(256)
#define DFU_MANAGED_STARTUP_PROBE_MAX_STRING UINT32_C(80)
#define DFU_MANAGED_STARTUP_PROBE_PROCESS_WARMUP UINT32_C(8)
#define DFU_MANAGED_STARTUP_PROBE_PROCESS_SAMPLE_PERIOD UINT32_C(120)
#define DFU_MANAGED_UI_STACK_MAX_WINDOWS UINT32_C(128)
#define DFU_MANAGED_UI_STACK_MAX_KNOWN_WINDOWS UINT32_C(64)
#define DFU_MANAGED_UI_STACK_MAX_RECORDS UINT32_C(64)

/* These are source-layout constants for the exact owner build.  They are used
 * only by the opt-in observer and every read is made through
 * process_vm_readv(), so an unreadable or changed managed layout fails closed. */
#define DFU_UI_MANAGER_WINDOWS_OFFSET ((uintptr_t)0x18u)
#define DFU_MANAGED_STACK_ARRAY_OFFSET ((uintptr_t)0x10u)
#define DFU_MANAGED_STACK_SIZE_OFFSET ((uintptr_t)0x18u)
#define DFU_MANAGED_ARRAY_LENGTH_OFFSET ((uintptr_t)0x18u)
#define DFU_MANAGED_ARRAY_DATA_OFFSET ((uintptr_t)0x20u)
#define DFU_MANAGED_STRING_LENGTH_OFFSET ((uintptr_t)0x10u)

enum dfu_managed_startup_probe_kind {
    DFU_PROBE_SCENE_START = 1,
    DFU_PROBE_POST_MESSAGE = 2,
    DFU_PROBE_PROCESS_MESSAGES = 3,
    DFU_PROBE_WIZARD_SETUP = 4,
    DFU_PROBE_OPTIONS_PANEL = 5,
    DFU_PROBE_START_TITLE_MENU = 6,
    DFU_PROBE_INIT_GAME = 7,
    DFU_PROBE_PATH_VALIDATED = 8,
    DFU_PROBE_SHOW_OPTIONS = 9,
    DFU_PROBE_PATH_VALIDATED_BRANCH = 10,
    DFU_PROBE_SHOW_OPTIONS_BRANCH = 11,
    DFU_PROBE_INPUT_ANY_KEY_BRANCH = 12,
    DFU_PROBE_SET_SCREEN_RESOLUTION = 13,
    DFU_PROBE_SET_SCREEN_RESOLUTION_RETURN = 14,
    DFU_PROBE_START_WINDOW_SETUP = 15,
    DFU_PROBE_START_NEW_GAME_WIZARD_SETUP = 16,
    DFU_PROBE_START_NEW_CHARACTER = 17,
    DFU_PROBE_PLAYER_ENTITY_ASSIGN_CHARACTER = 18,
    DFU_PROBE_STATE_START_GAME_HANDLER = 19,
    DFU_PROBE_STREAMING_INIT_PLAYER_TERRAIN = 20,
    DFU_PROBE_STREAMING_UPDATE_LOCATIONS = 21,
    DFU_PROBE_STREAMING_IS_READY = 22,
    DFU_PROBE_STREAMING_PLAYER_TERRAIN = 23,
    DFU_PROBE_PLAYER_GPS_CURRENT_MAP_PIXEL = 24,
    DFU_PROBE_INIT_GAME_PATH_BRANCH = 25,
    DFU_PROBE_UIWINDOW_FACTORY_GET_INSTANCE = 26,
    DFU_PROBE_UI_MANAGER_PUSH_WINDOW = 27,
    DFU_PROBE_DAGGERFALL_UNITY_AWAKE = 28,
    DFU_PROBE_DAGGERFALL_UNITY_SETUP_ARENA2_PATH = 29,
    DFU_PROBE_UIWINDOW_FACTORY_GET_INSTANCE_WITH_ARGS = 30,
    DFU_PROBE_CREATE_CHAR_RACE_SELECT_SETUP = 31,
    DFU_PROBE_CREATE_CHAR_GENDER_SELECT_SETUP = 32,
    DFU_PROBE_CREATE_CHAR_CHOOSE_CLASS_GEN_SETUP = 33,
    DFU_PROBE_CREATE_CHAR_CLASS_SELECT_SETUP = 34,
    DFU_PROBE_CREATE_CHAR_CHOOSE_BIO_SETUP = 35,
    DFU_PROBE_CREATE_CHAR_NAME_SELECT_SETUP = 36,
    DFU_PROBE_CREATE_CHAR_FACE_SELECT_SETUP = 37,
    DFU_PROBE_CREATE_CHAR_ADD_BONUS_STATS_SETUP = 38,
    DFU_PROBE_CREATE_CHAR_ADD_BONUS_SKILLS_SETUP = 39,
    DFU_PROBE_CREATE_CHAR_REFLEX_SELECT_SETUP = 40,
    DFU_PROBE_CREATE_CHAR_SUMMARY_SETUP = 41,
    DFU_PROBE_DAGGERFALL_MESSAGE_BOX_SETUP = 42,
    DFU_PROBE_START_NEW_GAME_WIZARD_SUMMARY_WINDOW_ON_CLOSE = 43,
    DFU_PROBE_START_NEW_GAME_WIZARD_START_NEW_GAME = 44,
    DFU_PROBE_CREATE_CHAR_RACE_SELECT_CLICK_HANDLER = 45,
    DFU_PROBE_CONFIRM_RACE_POPUP_ON_BUTTON_CLICK = 46,
    DFU_PROBE_CONFIRM_RACE_POPUP_ON_CANCEL = 47,
};

#if defined(__aarch64__)

static const unsigned char guard_scene_start[4] = {
    0xfe, 0x0f, 0x1d, 0xf8,
};
static const unsigned char guard_post_message[4] = {
    0xfe, 0x57, 0xbe, 0xa9,
};
static const unsigned char guard_process_messages[4] = {
    0xff, 0x43, 0x01, 0xd1,
};
static const unsigned char guard_wizard_setup[4] = {
    0xfe, 0x5f, 0xbd, 0xa9,
};
static const unsigned char guard_options_panel[4] = {
    0xe8, 0x0f, 0x19, 0xfc,
};
static const unsigned char guard_path_validated[4] = {
    0x00, 0x84, 0x40, 0x39,
};
static const unsigned char guard_show_options[4] = {
    0x00, 0xe8, 0x44, 0x39,
};
static const unsigned char guard_path_validated_branch[4] = {
    0xa8, 0x01, 0x00, 0x34,
};
static const unsigned char guard_show_options_branch[4] = {
    0x88, 0x00, 0x00, 0x35,
};
static const unsigned char guard_input_any_key_branch[4] = {
    0x00, 0x04, 0x00, 0x36,
};
static const unsigned char guard_set_screen_resolution[4] = {
    0xff, 0x03, 0x02, 0xd1,
};
static const unsigned char guard_set_screen_resolution_return[4] = {
    0xc0, 0x02, 0x40, 0xf9,
};
static const unsigned char guard_start_window_setup[4] = {
    0xfe, 0x67, 0xbc, 0xa9,
};
static const unsigned char guard_start_new_game_wizard_setup[4] = {
    0xfe, 0x57, 0xbe, 0xa9,
};
static const unsigned char guard_start_new_character[4] = {
    0xfd, 0x0f, 0x1b, 0xf8,
};
static const unsigned char guard_player_entity_assign_character[4] = {
    0xfe, 0x67, 0xbc, 0xa9,
};
static const unsigned char guard_state_start_game_handler[4] = {
    0xfe, 0x57, 0xbe, 0xa9,
};
static const unsigned char guard_streaming_init_player_terrain[4] = {
    0xff, 0x43, 0x02, 0xd1,
};
static const unsigned char guard_streaming_update_locations[4] = {
    0xfe, 0x57, 0xbe, 0xa9,
};
static const unsigned char guard_streaming_is_ready[4] = {
    0x01, 0x00, 0x00, 0x14,
};
static const unsigned char guard_streaming_player_terrain[4] = {
    0x01, 0x00, 0x00, 0x14,
};
static const unsigned char guard_player_gps_current_map_pixel[4] = {
    0xfe, 0x57, 0xbe, 0xa9,
};
static const unsigned char guard_init_game_path_branch[4] = {
    0x28, 0x09, 0x00, 0x34,
};
static const unsigned char guard_uiwindow_factory_get_instance[4] = {
    0xfe, 0x0f, 0x1d, 0xf8,
};
static const unsigned char guard_ui_manager_push_window[4] = {
    0xfe, 0x0f, 0x1d, 0xf8,
};
static const unsigned char guard_daggerfall_unity_awake[4] = {
    0xfe, 0x57, 0xbe, 0xa9,
};
static const unsigned char guard_daggerfall_unity_setup_arena2_path[4] = {
    0xff, 0x43, 0x01, 0xd1,
};
static const unsigned char guard_uiwindow_factory_get_instance_with_args[4] = {
    0xfe, 0x0f, 0x1d, 0xf8,
};
static const unsigned char guard_create_char_race_select_setup[4] = {
    0xfe, 0x0f, 0x1d, 0xf8,
};
static const unsigned char guard_create_char_race_select_click_handler[4] = {
    0xe9, 0x23, 0xbc, 0x6d,
};
static const unsigned char guard_confirm_race_popup_on_button_click[4] = {
    0xfe, 0x0f, 0x1f, 0xf8,
};
static const unsigned char guard_confirm_race_popup_on_cancel[4] = {
    0xfe, 0x4f, 0xbf, 0xa9,
};
static const unsigned char guard_create_char_gender_select_setup[4] = {
    0xfe, 0x0f, 0x1c, 0xf8,
};
static const unsigned char guard_create_char_choose_class_gen_setup[4] = {
    0xeb, 0x2b, 0xbb, 0x6d,
};
static const unsigned char guard_create_char_class_select_setup[4] = {
    0xfe, 0x6f, 0xbb, 0xa9,
};
static const unsigned char guard_create_char_choose_bio_setup[4] = {
    0xeb, 0x2b, 0xbb, 0x6d,
};
static const unsigned char guard_create_char_name_select_setup[4] = {
    0xfe, 0x5f, 0xbd, 0xa9,
};
static const unsigned char guard_create_char_face_select_setup[4] = {
    0xfe, 0x5f, 0xbd, 0xa9,
};
static const unsigned char guard_create_char_add_bonus_stats_setup[4] = {
    0xe8, 0x0f, 0x1a, 0xfc,
};
static const unsigned char guard_create_char_add_bonus_skills_setup[4] = {
    0xfe, 0x0f, 0x1d, 0xf8,
};
static const unsigned char guard_create_char_reflex_select_setup[4] = {
    0xea, 0x0f, 0x1b, 0xfc,
};
static const unsigned char guard_create_char_summary_setup[4] = {
    0xe8, 0x0f, 0x1c, 0xfc,
};
static const unsigned char guard_daggerfall_message_box_setup[4] = {
    0xe8, 0x0f, 0x1d, 0xfc,
};
static const unsigned char guard_start_new_game_wizard_summary_window_on_close[4] = {
    0xfe, 0x0f, 0x1e, 0xf8,
};
static const unsigned char guard_start_new_game_wizard_start_new_game[4] = {
    0xfe, 0x67, 0xbc, 0xa9,
};

extern void dfu_managed_startup_probe_scene_start(void);
extern void dfu_managed_startup_probe_post_message(void);
extern void dfu_managed_startup_probe_process_messages(void);
extern void dfu_managed_startup_probe_wizard_setup(void);
extern void dfu_managed_startup_probe_options_panel(void);
extern void dfu_managed_startup_probe_start_title_menu(void);
extern void dfu_managed_startup_probe_init_game(void);
extern void dfu_managed_startup_probe_path_validated(void);
extern void dfu_managed_startup_probe_show_options(void);
extern void dfu_managed_startup_probe_path_validated_branch(void);
extern void dfu_managed_startup_probe_show_options_branch(void);
extern void dfu_managed_startup_probe_input_any_key_branch(void);
extern void dfu_managed_startup_probe_set_screen_resolution(void);
extern void dfu_managed_startup_probe_set_screen_resolution_return(void);
extern void dfu_managed_startup_probe_start_window_setup(void);
extern void dfu_managed_startup_probe_start_new_game_wizard_setup(void);
extern void dfu_managed_startup_probe_start_new_character(void);
extern void dfu_managed_startup_probe_player_entity_assign_character(void);
extern void dfu_managed_startup_probe_state_start_game_handler(void);
extern void dfu_managed_startup_probe_streaming_init_player_terrain(void);
extern void dfu_managed_startup_probe_streaming_update_locations(void);
extern void dfu_managed_startup_probe_streaming_is_ready(void);
extern void dfu_managed_startup_probe_streaming_player_terrain(void);
extern void dfu_managed_startup_probe_player_gps_current_map_pixel(void);
extern void dfu_managed_startup_probe_uiwindow_factory_get_instance(void);
extern void dfu_managed_startup_probe_ui_manager_push_window(void);
extern void dfu_managed_startup_probe_daggerfall_unity_awake(void);
extern void dfu_managed_startup_probe_daggerfall_unity_setup_arena2_path(void);
extern void dfu_managed_startup_probe_uiwindow_factory_get_instance_with_args(void);
extern void dfu_managed_startup_probe_init_game_path_branch(void);
extern void dfu_managed_startup_probe_create_char_race_select_setup(void);
extern void dfu_managed_startup_probe_create_char_gender_select_setup(void);
extern void dfu_managed_startup_probe_create_char_choose_class_gen_setup(void);
extern void dfu_managed_startup_probe_create_char_class_select_setup(void);
extern void dfu_managed_startup_probe_create_char_choose_bio_setup(void);
extern void dfu_managed_startup_probe_create_char_name_select_setup(void);
extern void dfu_managed_startup_probe_create_char_face_select_setup(void);
extern void dfu_managed_startup_probe_create_char_add_bonus_stats_setup(void);
extern void dfu_managed_startup_probe_create_char_add_bonus_skills_setup(void);
extern void dfu_managed_startup_probe_create_char_reflex_select_setup(void);
extern void dfu_managed_startup_probe_create_char_summary_setup(void);
extern void dfu_managed_startup_probe_daggerfall_message_box_setup(void);
extern void dfu_managed_startup_probe_start_new_game_wizard_summary_window_on_close(void);
extern void dfu_managed_startup_probe_start_new_game_wizard_start_new_game(void);
extern void dfu_managed_startup_probe_create_char_race_select_click_handler(void);
extern void dfu_managed_startup_probe_confirm_race_popup_on_button_click(void);
extern void dfu_managed_startup_probe_confirm_race_popup_on_cancel(void);

uintptr_t dfu_managed_probe_cont_scene_start;
uintptr_t dfu_managed_probe_cont_post_message;
uintptr_t dfu_managed_probe_cont_process_messages;
uintptr_t dfu_managed_probe_cont_wizard_setup;
uintptr_t dfu_managed_probe_cont_options_panel;
uintptr_t dfu_managed_probe_cont_start_title_menu;
uintptr_t dfu_managed_probe_cont_init_game;
uintptr_t dfu_managed_probe_cont_path_validated;
uintptr_t dfu_managed_probe_cont_show_options;
uintptr_t dfu_managed_probe_cont_set_screen_resolution_return;

uintptr_t dfu_managed_probe_branch_cont_path_validated;
uintptr_t dfu_managed_probe_branch_target_path_validated;
uintptr_t dfu_managed_probe_branch_cont_show_options;
uintptr_t dfu_managed_probe_branch_target_show_options;
uintptr_t dfu_managed_probe_branch_cont_input_any_key;
uintptr_t dfu_managed_probe_branch_target_input_any_key;
uintptr_t dfu_managed_probe_branch_cont_init_game_path;
uintptr_t dfu_managed_probe_branch_target_init_game_path;
uintptr_t dfu_managed_probe_cont_set_screen_resolution;
uintptr_t dfu_managed_probe_cont_start_window_setup;
uintptr_t dfu_managed_probe_cont_start_new_game_wizard_setup;
uintptr_t dfu_managed_probe_cont_start_new_character;
uintptr_t dfu_managed_probe_cont_player_entity_assign_character;
uintptr_t dfu_managed_probe_cont_state_start_game_handler;
uintptr_t dfu_managed_probe_cont_streaming_init_player_terrain;
uintptr_t dfu_managed_probe_cont_streaming_update_locations;
uintptr_t dfu_managed_probe_cont_streaming_is_ready;
uintptr_t dfu_managed_probe_cont_streaming_player_terrain;
uintptr_t dfu_managed_probe_cont_player_gps_current_map_pixel;
uintptr_t dfu_managed_probe_cont_uiwindow_factory_get_instance;
uintptr_t dfu_managed_probe_cont_ui_manager_push_window;
uintptr_t dfu_managed_probe_cont_daggerfall_unity_awake;
uintptr_t dfu_managed_probe_cont_daggerfall_unity_setup_arena2_path;
uintptr_t dfu_managed_probe_cont_uiwindow_factory_get_instance_with_args;
uintptr_t dfu_managed_probe_cont_create_char_race_select_setup;
uintptr_t dfu_managed_probe_cont_create_char_gender_select_setup;
uintptr_t dfu_managed_probe_cont_create_char_choose_class_gen_setup;
uintptr_t dfu_managed_probe_cont_create_char_class_select_setup;
uintptr_t dfu_managed_probe_cont_create_char_choose_bio_setup;
uintptr_t dfu_managed_probe_cont_create_char_name_select_setup;
uintptr_t dfu_managed_probe_cont_create_char_face_select_setup;
uintptr_t dfu_managed_probe_cont_create_char_add_bonus_stats_setup;
uintptr_t dfu_managed_probe_cont_create_char_add_bonus_skills_setup;
uintptr_t dfu_managed_probe_cont_create_char_reflex_select_setup;
uintptr_t dfu_managed_probe_cont_create_char_summary_setup;
uintptr_t dfu_managed_probe_cont_daggerfall_message_box_setup;
uintptr_t dfu_managed_probe_cont_start_new_game_wizard_summary_window_on_close;
uintptr_t dfu_managed_probe_cont_start_new_game_wizard_start_new_game;
uintptr_t dfu_managed_probe_cont_create_char_race_select_click_handler;
uintptr_t dfu_managed_probe_cont_confirm_race_popup_on_button_click;
uintptr_t dfu_managed_probe_cont_confirm_race_popup_on_cancel;

typedef struct dfu_managed_startup_probe_target {
    const char *name;
    uint64_t vma;
    const unsigned char *guard;
    size_t guard_size;
    uintptr_t *continuation;
    void (*entry)(void);
} dfu_managed_startup_probe_target;

static dfu_managed_startup_probe_target probe_targets[] = {
    {"SceneControl.Start", UINT64_C(0x20e1650), guard_scene_start,
     sizeof(guard_scene_start), &dfu_managed_probe_cont_scene_start,
     dfu_managed_startup_probe_scene_start},
    {"DaggerfallUI.PostMessage", UINT64_C(0x1e28cfc), guard_post_message,
     sizeof(guard_post_message), &dfu_managed_probe_cont_post_message,
     dfu_managed_startup_probe_post_message},
    {"DaggerfallUI.ProcessMessages", UINT64_C(0x1e29cf0),
     guard_process_messages, sizeof(guard_process_messages),
     &dfu_managed_probe_cont_process_messages,
     dfu_managed_startup_probe_process_messages},
    {"DaggerfallUnitySetupGameWizard.Setup", UINT64_C(0x1f51190),
     guard_wizard_setup, sizeof(guard_wizard_setup),
     &dfu_managed_probe_cont_wizard_setup,
     dfu_managed_startup_probe_wizard_setup},
    {"DaggerfallUnitySetupGameWizard.ShowOptionsPanel", UINT64_C(0x1f5325c),
     guard_options_panel, sizeof(guard_options_panel),
     &dfu_managed_probe_cont_options_panel,
     dfu_managed_startup_probe_options_panel},
    {"StartGameBehaviour.StartTitleMenu", UINT64_C(0x20e27e0),
     guard_post_message, sizeof(guard_post_message),
     &dfu_managed_probe_cont_start_title_menu,
     dfu_managed_startup_probe_start_title_menu},
    {"DaggerfallUI.InitGame", UINT64_C(0x1e2b490), guard_wizard_setup,
     sizeof(guard_wizard_setup), &dfu_managed_probe_cont_init_game,
     dfu_managed_startup_probe_init_game},
    {"DaggerfallUnity.get_IsPathValidated", UINT64_C(0x2128da8),
     guard_path_validated, sizeof(guard_path_validated),
     &dfu_managed_probe_cont_path_validated,
     dfu_managed_startup_probe_path_validated},
    {"SettingsManager.get_ShowOptionsAtStart", UINT64_C(0x1d3bbc8),
     guard_show_options, sizeof(guard_show_options),
     &dfu_managed_probe_cont_show_options,
     dfu_managed_startup_probe_show_options},
    {"SceneControl.Start.after.SetScreenResolution", UINT64_C(0x20e1794),
     guard_set_screen_resolution_return,
     sizeof(guard_set_screen_resolution_return),
     &dfu_managed_probe_cont_set_screen_resolution_return,
     dfu_managed_startup_probe_set_screen_resolution_return},
    {"DaggerfallStartWindow.Setup", UINT64_C(0x1f36164),
     guard_start_window_setup, sizeof(guard_start_window_setup),
     &dfu_managed_probe_cont_start_window_setup,
     dfu_managed_startup_probe_start_window_setup},
    {"StartNewGameWizard.Setup", UINT64_C(0x1f333a4),
     guard_start_new_game_wizard_setup,
     sizeof(guard_start_new_game_wizard_setup),
     &dfu_managed_probe_cont_start_new_game_wizard_setup,
     dfu_managed_startup_probe_start_new_game_wizard_setup},
    {"StartGameBehaviour.StartNewCharacter", UINT64_C(0x20e2af0),
     guard_start_new_character, sizeof(guard_start_new_character),
     &dfu_managed_probe_cont_start_new_character,
     dfu_managed_startup_probe_start_new_character},
    {"PlayerEntity.AssignCharacter", UINT64_C(0x20a14c4),
     guard_player_entity_assign_character,
     sizeof(guard_player_entity_assign_character),
     &dfu_managed_probe_cont_player_entity_assign_character,
     dfu_managed_startup_probe_player_entity_assign_character},
    {"StateManager.StartGameBehaviour.OnStartGame", UINT64_C(0x1e87728),
     guard_state_start_game_handler, sizeof(guard_state_start_game_handler),
     &dfu_managed_probe_cont_state_start_game_handler,
     dfu_managed_startup_probe_state_start_game_handler},
    {"StreamingWorld.InitPlayerTerrain", UINT64_C(0x1d45960),
     guard_streaming_init_player_terrain,
     sizeof(guard_streaming_init_player_terrain),
     &dfu_managed_probe_cont_streaming_init_player_terrain,
     dfu_managed_startup_probe_streaming_init_player_terrain},
    {"StreamingWorld.UpdateLocations", UINT64_C(0x1d45c18),
     guard_streaming_update_locations,
     sizeof(guard_streaming_update_locations),
     &dfu_managed_probe_cont_streaming_update_locations,
     dfu_managed_startup_probe_streaming_update_locations},
    {"StreamingWorld.get_IsReady", UINT64_C(0x1d45040),
     guard_streaming_is_ready, sizeof(guard_streaming_is_ready),
     &dfu_managed_probe_cont_streaming_is_ready,
     dfu_managed_startup_probe_streaming_is_ready},
    {"StreamingWorld.get_PlayerTerrainTransform", UINT64_C(0x1d452ec),
     guard_streaming_player_terrain, sizeof(guard_streaming_player_terrain),
     &dfu_managed_probe_cont_streaming_player_terrain,
     dfu_managed_startup_probe_streaming_player_terrain},
    {"PlayerGPS.get_CurrentMapPixel", UINT64_C(0x215453c),
     guard_player_gps_current_map_pixel,
     sizeof(guard_player_gps_current_map_pixel),
     &dfu_managed_probe_cont_player_gps_current_map_pixel,
     dfu_managed_startup_probe_player_gps_current_map_pixel},
    {"UIWindowFactory.GetInstance", UINT64_C(0x1f62284),
     guard_uiwindow_factory_get_instance,
     sizeof(guard_uiwindow_factory_get_instance),
     &dfu_managed_probe_cont_uiwindow_factory_get_instance,
     dfu_managed_startup_probe_uiwindow_factory_get_instance},
    {"UserInterfaceManager.PushWindow", UINT64_C(0x1fa0428),
     guard_ui_manager_push_window, sizeof(guard_ui_manager_push_window),
     &dfu_managed_probe_cont_ui_manager_push_window,
     dfu_managed_startup_probe_ui_manager_push_window},
    {"DaggerfallUnity.Awake", UINT64_C(0x21293b4),
     guard_daggerfall_unity_awake, sizeof(guard_daggerfall_unity_awake),
     &dfu_managed_probe_cont_daggerfall_unity_awake,
     dfu_managed_startup_probe_daggerfall_unity_awake},
    {"DaggerfallUnity.SetupArena2Path", UINT64_C(0x21295d4),
     guard_daggerfall_unity_setup_arena2_path,
     sizeof(guard_daggerfall_unity_setup_arena2_path),
     &dfu_managed_probe_cont_daggerfall_unity_setup_arena2_path,
     dfu_managed_startup_probe_daggerfall_unity_setup_arena2_path},
    {"UIWindowFactory.GetInstanceWithArgs", UINT64_C(0x1f62544),
     guard_uiwindow_factory_get_instance_with_args,
     sizeof(guard_uiwindow_factory_get_instance_with_args),
     &dfu_managed_probe_cont_uiwindow_factory_get_instance_with_args,
     dfu_managed_startup_probe_uiwindow_factory_get_instance_with_args},
    {"CreateCharRaceSelect.Setup", UINT64_C(0x1eb5bf0),
     guard_create_char_race_select_setup,
     sizeof(guard_create_char_race_select_setup),
     &dfu_managed_probe_cont_create_char_race_select_setup,
     dfu_managed_startup_probe_create_char_race_select_setup},
    {"CreateCharRaceSelect.ClickHandler", UINT64_C(0x1eb5f7c),
     guard_create_char_race_select_click_handler,
     sizeof(guard_create_char_race_select_click_handler),
     &dfu_managed_probe_cont_create_char_race_select_click_handler,
     dfu_managed_startup_probe_create_char_race_select_click_handler},
    {"ConfirmRacePopup.OnButtonClick", UINT64_C(0x1eb63a4),
     guard_confirm_race_popup_on_button_click,
     sizeof(guard_confirm_race_popup_on_button_click),
     &dfu_managed_probe_cont_confirm_race_popup_on_button_click,
     dfu_managed_startup_probe_confirm_race_popup_on_button_click},
    {"ConfirmRacePopup.OnCancel", UINT64_C(0x1eb63f0),
     guard_confirm_race_popup_on_cancel,
     sizeof(guard_confirm_race_popup_on_cancel),
     &dfu_managed_probe_cont_confirm_race_popup_on_cancel,
     dfu_managed_startup_probe_confirm_race_popup_on_cancel},
    {"CreateCharGenderSelect.Setup", UINT64_C(0x1eb5140),
     guard_create_char_gender_select_setup,
     sizeof(guard_create_char_gender_select_setup),
     &dfu_managed_probe_cont_create_char_gender_select_setup,
     dfu_managed_startup_probe_create_char_gender_select_setup},
    {"CreateCharChooseClassGen.Setup", UINT64_C(0x1eac948),
     guard_create_char_choose_class_gen_setup,
     sizeof(guard_create_char_choose_class_gen_setup),
     &dfu_managed_probe_cont_create_char_choose_class_gen_setup,
     dfu_managed_startup_probe_create_char_choose_class_gen_setup},
    {"CreateCharClassSelect.Setup", UINT64_C(0x1eafdc0),
     guard_create_char_class_select_setup,
     sizeof(guard_create_char_class_select_setup),
     &dfu_managed_probe_cont_create_char_class_select_setup,
     dfu_managed_startup_probe_create_char_class_select_setup},
    {"CreateCharChooseBio.Setup", UINT64_C(0x1eac59c),
     guard_create_char_choose_bio_setup,
     sizeof(guard_create_char_choose_bio_setup),
     &dfu_managed_probe_cont_create_char_choose_bio_setup,
     dfu_managed_startup_probe_create_char_choose_bio_setup},
    {"CreateCharNameSelect.Setup", UINT64_C(0x1eb55b8),
     guard_create_char_name_select_setup,
     sizeof(guard_create_char_name_select_setup),
     &dfu_managed_probe_cont_create_char_name_select_setup,
     dfu_managed_startup_probe_create_char_name_select_setup},
    {"CreateCharFaceSelect.Setup", UINT64_C(0x1eb4ed8),
     guard_create_char_face_select_setup,
     sizeof(guard_create_char_face_select_setup),
     &dfu_managed_probe_cont_create_char_face_select_setup,
     dfu_managed_startup_probe_create_char_face_select_setup},
    {"CreateCharAddBonusStats.Setup", UINT64_C(0x1eaadc4),
     guard_create_char_add_bonus_stats_setup,
     sizeof(guard_create_char_add_bonus_stats_setup),
     &dfu_managed_probe_cont_create_char_add_bonus_stats_setup,
     dfu_managed_startup_probe_create_char_add_bonus_stats_setup},
    {"CreateCharAddBonusSkills.Setup", UINT64_C(0x1eaa928),
     guard_create_char_add_bonus_skills_setup,
     sizeof(guard_create_char_add_bonus_skills_setup),
     &dfu_managed_probe_cont_create_char_add_bonus_skills_setup,
     dfu_managed_startup_probe_create_char_add_bonus_skills_setup},
    {"CreateCharReflexSelect.Setup", UINT64_C(0x1eb6450),
     guard_create_char_reflex_select_setup,
     sizeof(guard_create_char_reflex_select_setup),
     &dfu_managed_probe_cont_create_char_reflex_select_setup,
     dfu_managed_startup_probe_create_char_reflex_select_setup},
    {"CreateCharSummary.Setup", UINT64_C(0x1ebbcf0),
     guard_create_char_summary_setup,
     sizeof(guard_create_char_summary_setup),
     &dfu_managed_probe_cont_create_char_summary_setup,
     dfu_managed_startup_probe_create_char_summary_setup},
    {"DaggerfallMessageBox.Setup", UINT64_C(0x1f18fe0),
     guard_daggerfall_message_box_setup,
     sizeof(guard_daggerfall_message_box_setup),
     &dfu_managed_probe_cont_daggerfall_message_box_setup,
     dfu_managed_startup_probe_daggerfall_message_box_setup},
    {"StartNewGameWizard.SummaryWindow_OnClose", UINT64_C(0x1f359a4),
     guard_start_new_game_wizard_summary_window_on_close,
     sizeof(guard_start_new_game_wizard_summary_window_on_close),
     &dfu_managed_probe_cont_start_new_game_wizard_summary_window_on_close,
     dfu_managed_startup_probe_start_new_game_wizard_summary_window_on_close},
    {"StartNewGameWizard.StartNewGame", UINT64_C(0x1f35b38),
     guard_start_new_game_wizard_start_new_game,
     sizeof(guard_start_new_game_wizard_start_new_game),
     &dfu_managed_probe_cont_start_new_game_wizard_start_new_game,
     dfu_managed_startup_probe_start_new_game_wizard_start_new_game},
};

/* These branches read fields directly in the optimized owner build.  The
 * getter entry points above are retained as supplementary evidence, but they
 * cannot prove the condition used by SceneControl.Start when IL2CPP inlines
 * the field load. */
typedef struct dfu_managed_startup_probe_branch_target {
    const char *name;
    uint64_t vma;
    const unsigned char *guard;
    size_t guard_size;
    uintptr_t *continuation;
    uintptr_t *taken_target;
    uintptr_t taken_delta;
    void (*entry)(void);
} dfu_managed_startup_probe_branch_target;

static dfu_managed_startup_probe_branch_target branch_targets[] = {
    {"SceneControl.Start.IsPathValidated", UINT64_C(0x20e17b4),
     guard_path_validated_branch, sizeof(guard_path_validated_branch),
     &dfu_managed_probe_branch_cont_path_validated,
     &dfu_managed_probe_branch_target_path_validated, (uintptr_t)0x34u,
     dfu_managed_startup_probe_path_validated_branch},
    {"SceneControl.Start.ShowOptionsAtStart", UINT64_C(0x20e17d8),
     guard_show_options_branch, sizeof(guard_show_options_branch),
     &dfu_managed_probe_branch_cont_show_options,
     &dfu_managed_probe_branch_target_show_options, (uintptr_t)0x10u,
     dfu_managed_startup_probe_show_options_branch},
    {"SceneControl.Start.InputAnyKey", UINT64_C(0x20e17e4),
     guard_input_any_key_branch, sizeof(guard_input_any_key_branch),
     &dfu_managed_probe_branch_cont_input_any_key,
     &dfu_managed_probe_branch_target_input_any_key, (uintptr_t)0x80u,
     dfu_managed_startup_probe_input_any_key_branch},
    {"DaggerfallUI.InitGame.IsPathValidated", UINT64_C(0x1e2b4dc),
     guard_init_game_path_branch, sizeof(guard_init_game_path_branch),
     &dfu_managed_probe_branch_cont_init_game_path,
     &dfu_managed_probe_branch_target_init_game_path, (uintptr_t)0x124u,
     dfu_managed_startup_probe_init_game_path_branch},
};

typedef struct dfu_managed_startup_probe_resolution_target {
    const char *name;
    uint64_t vma;
    const unsigned char *guard;
    size_t guard_size;
    uintptr_t *continuation;
    void (*entry)(void);
} dfu_managed_startup_probe_resolution_target;

static dfu_managed_startup_probe_resolution_target resolution_target = {
    "Screen.SetResolution", UINT64_C(0x1d3c41c),
    guard_set_screen_resolution, sizeof(guard_set_screen_resolution),
    &dfu_managed_probe_cont_set_screen_resolution,
    dfu_managed_startup_probe_set_screen_resolution,
};

static volatile uint32_t probe_record_count;
static volatile uint32_t process_entry_observation_count;
static volatile uint32_t process_return_observation_count;
static volatile uint32_t gameplay_entry_observation_count[10];
static volatile uint32_t gameplay_return_observation_count[10];

static uintptr_t ui_manager_pointer;
static uintptr_t known_window_pointers[DFU_MANAGED_UI_STACK_MAX_KNOWN_WINDOWS];
static uintptr_t known_window_types[DFU_MANAGED_UI_STACK_MAX_KNOWN_WINDOWS];
static uint32_t known_window_count;
static uint32_t ui_stack_record_count;
static int ui_stack_previous_valid;
static int ui_stack_previous_readable;
static uintptr_t ui_stack_previous_manager;
static uint32_t ui_stack_previous_raw_count;
static uintptr_t ui_stack_previous_top;
static uintptr_t ui_stack_previous_top_type;

extern void dfu_automated_input_note_managed_probe_event(const char *name,
                                                         int is_return)
    __attribute__((weak));
extern void dfu_automated_input_note_managed_probe_return(const char *name,
                                                          uintptr_t result)
    __attribute__((weak));
extern void dfu_automated_input_trace_event(const char *layer,
                                            const char *event,
                                            const char *fields)
    __attribute__((weak));
extern uint64_t dfu_graphics_next_host_frame_number(void)
    __attribute__((weak));

static uint64_t managed_probe_monotonic_nanos(void)
{
    struct timespec now;

    if (clock_gettime(CLOCK_MONOTONIC, &now) != 0)
        return 0;
    return (uint64_t)now.tv_sec * UINT64_C(1000000000) +
           (uint64_t)now.tv_nsec;
}

static void phase24_signal_vidplayer_pop(uint64_t timestamp_ns,
                                         uint64_t frame_hint)
{
    const char *path;
    char temporary[PATH_MAX];
    FILE *output;

    if (!getenv("DFU_PHASE24_CAPTURE") ||
        strcmp(getenv("DFU_PHASE24_CAPTURE"), "1") != 0)
        return;
    path = getenv("DFU_PHASE24_POP_BARRIER_FILE");
    if (!path || !*path || access(path, F_OK) == 0)
        return;
    if (snprintf(temporary, sizeof(temporary), "%s.tmp", path) >=
        (int)sizeof(temporary))
        return;
    output = fopen(temporary, "w");
    if (!output)
        return;
    if (fprintf(output, "timestamp_ns=%" PRIu64 " frame=%" PRIu64 "\n",
                timestamp_ns, frame_hint) < 0 || fflush(output) != 0 ||
        fsync(fileno(output)) != 0) {
        (void)fclose(output);
        (void)unlink(temporary);
        return;
    }
    if (fclose(output) != 0) {
        (void)unlink(temporary);
        return;
    }
    if (rename(temporary, path) != 0)
        (void)unlink(temporary);
    if (dfu_diag_is_active()) {
        char detail[192];
        (void)snprintf(detail, sizeof(detail),
                       "timestamp_ns=%" PRIu64 " frame=%" PRIu64,
                       timestamp_ns, frame_hint);
        dfu_diag_emit("phase24-vidplayer-pop-observed", detail);
    }
}
extern int dfu_input_observation_probe_get_last_cursor(
    float *unity_x, float *unity_y, float *visual_x, float *visual_y,
    int *using_controller, int *draw_branch) __attribute__((weak));

#endif /* __aarch64__ */

int dfu_managed_startup_probe_requested(void)
{
    const char *value = getenv("DFU_MANAGED_STARTUP_PROBE");
    return value && strcmp(value, "1") == 0;
}

#if defined(__aarch64__)

static int module_basename_is_libil2cpp(const char *module_path)
{
    const char *basename;

    if (!module_path)
        return 0;
    basename = strrchr(module_path, '/');
    basename = basename ? basename + 1 : module_path;
    return strcmp(basename, "libil2cpp.so") == 0;
}

static int read_guest_bytes(uintptr_t address, void *destination, size_t size)
{
#ifdef SYS_process_vm_readv
    struct iovec local = {
        .iov_base = destination,
        .iov_len = size,
    };
    struct iovec remote = {
        .iov_base = (void *)address,
        .iov_len = size,
    };
    ssize_t result = syscall(SYS_process_vm_readv, getpid(), &local, 1,
                             &remote, 1, 0);
    return result == (ssize_t)size;
#else
    (void)address;
    (void)destination;
    (void)size;
    return 0;
#endif
}

static int read_guest_u8(uintptr_t address, unsigned *value)
{
    unsigned char byte;

    if (!value || !read_guest_bytes(address, &byte, sizeof(byte)))
        return 0;
    *value = byte;
    return 1;
}

static int read_guest_u32(uintptr_t address, uint32_t *value)
{
    uint32_t word;

    if (!value || !read_guest_bytes(address, &word, sizeof(word)))
        return 0;
    *value = word;
    return 1;
}

static int guest_address_with_offset(uintptr_t base, uintptr_t offset,
                                     uintptr_t *address)
{
    if (!address || base > UINTPTR_MAX - offset)
        return 0;
    *address = base + offset;
    return 1;
}

static int read_guest_pointer(uintptr_t address, uintptr_t *value)
{
    uintptr_t pointer = 0;

    if (!value || !read_guest_bytes(address, &pointer, sizeof(pointer)))
        return 0;
    *value = pointer;
    return 1;
}

static int read_guest_pointer_at(uintptr_t base, uintptr_t offset,
                                 uintptr_t *value)
{
    uintptr_t address;

    return guest_address_with_offset(base, offset, &address) &&
           read_guest_pointer(address, value);
}

static int managed_pointer_plausible(uintptr_t pointer)
{
    return pointer != 0u && (pointer & (sizeof(uintptr_t) - 1u)) == 0u;
}

static const char *managed_window_type_name(uintptr_t type)
{
    switch (type) {
    case 26u:
        return "DaggerfallStartWindow";
    case 37u:
        return "DaggerfallVidPlayerWindow";
    case 25u:
        return "StartNewGameWizard";
    case 0x1001u:
        return "DaggerfallMessageBox";
    default:
        return "unknown";
    }
}

static void remember_managed_window_type(uintptr_t window, uintptr_t type)
{
    if (!managed_pointer_plausible(window))
        return;
    for (uint32_t index = 0; index < known_window_count; ++index) {
        if (known_window_pointers[index] == window) {
            known_window_types[index] = type;
            return;
        }
    }
    if (known_window_count >= DFU_MANAGED_UI_STACK_MAX_KNOWN_WINDOWS)
        return;
    known_window_pointers[known_window_count] = window;
    known_window_types[known_window_count] = type;
    ++known_window_count;
}

static uintptr_t managed_window_type_for_pointer(uintptr_t window)
{
    if (!managed_pointer_plausible(window))
        return 0u;
    for (uint32_t index = 0; index < known_window_count; ++index) {
        if (known_window_pointers[index] == window)
            return known_window_types[index];
    }
    return 0u;
}

static int read_managed_ui_stack(uintptr_t manager, uint32_t *raw_count,
                                 uintptr_t *top)
{
    uintptr_t stack = 0;
    uintptr_t array = 0;
    uint32_t count = 0;
    uint32_t length = 0;
    uintptr_t element_base;
    uintptr_t element_address;

    if (!raw_count || !top || !managed_pointer_plausible(manager) ||
        !read_guest_pointer_at(manager, DFU_UI_MANAGER_WINDOWS_OFFSET,
                               &stack) ||
        !managed_pointer_plausible(stack) ||
        !read_guest_pointer_at(stack, DFU_MANAGED_STACK_ARRAY_OFFSET, &array) ||
        !read_guest_u32(stack + DFU_MANAGED_STACK_SIZE_OFFSET, &count) ||
        count > DFU_MANAGED_UI_STACK_MAX_WINDOWS ||
        !managed_pointer_plausible(array) ||
        !read_guest_u32(array + DFU_MANAGED_ARRAY_LENGTH_OFFSET, &length) ||
        count > length) {
        return 0;
    }

    *raw_count = count;
    *top = 0u;
    if (count == 0u)
        return 1;
    if (!guest_address_with_offset(array, DFU_MANAGED_ARRAY_DATA_OFFSET,
                                   &element_base) ||
        (uintptr_t)(count - 1u) >
            (UINTPTR_MAX - element_base) / sizeof(uintptr_t))
        return 0;
    element_address = element_base +
                      (uintptr_t)(count - 1u) * sizeof(uintptr_t);
    if (!read_guest_pointer(element_address, top))
        return 0;
    return 1;
}

static void emit_managed_ui_stack_snapshot(uintptr_t manager,
                                           const char *reason, int force)
{
    uint32_t raw_count = 0;
    uintptr_t top = 0u;
    uintptr_t top_type = 0u;
    int readable;
    int changed;
    int window_count;
    const char *transition = "initial";
    uint32_t sequence;
    uint64_t snapshot_timestamp_ns = managed_probe_monotonic_nanos();
    uint64_t snapshot_frame_hint = dfu_graphics_next_host_frame_number
                                       ? dfu_graphics_next_host_frame_number()
                                       : 0;
    char detail[768];
    char trace_fields[640];

    if (!reason || !managed_pointer_plausible(manager))
        return;
    readable = read_managed_ui_stack(manager, &raw_count, &top);
    if (readable)
        top_type = managed_window_type_for_pointer(top);
    if (!readable) {
        if (ui_stack_previous_valid && !ui_stack_previous_readable &&
            ui_stack_previous_manager == manager && !force)
            return;
        sequence = ui_stack_record_count++;
        if (sequence >= DFU_MANAGED_UI_STACK_MAX_RECORDS)
            return;
        (void)snprintf(detail, sizeof(detail),
                       "sequence=%" PRIu32 " reason=%s manager=%p"
                       " readable=0 raw_count=unreadable window_count=unreadable"
                       " top=unreadable top_type_id=0 top_type=unknown"
                       " transition=unreadable timestamp_ns=%" PRIu64
                       " frame_hint=%" PRIu64,
                       sequence, reason, (void *)manager,
                       snapshot_timestamp_ns, snapshot_frame_hint);
        dfu_diag_emit("managed-ui-stack", detail);
        if (dfu_automated_input_trace_event) {
            (void)snprintf(trace_fields, sizeof(trace_fields),
                           "name=UserInterfaceManager.Stack sequence=%" PRIu32
                           " reason=%s readable=0 raw_count=unreadable"
                           " window_count=unreadable top_present=0"
                           " top_type_id=0 top_type=unknown transition=unreadable",
                           sequence, reason);
            dfu_automated_input_trace_event("UNITY_DFU", "ui-stack",
                                            trace_fields);
        }
        ui_stack_previous_valid = 1;
        ui_stack_previous_readable = 0;
        ui_stack_previous_manager = manager;
        return;
    }

    window_count = raw_count == 0u ? -1 : (int)raw_count - 1;
    changed = !ui_stack_previous_valid || !ui_stack_previous_readable ||
              ui_stack_previous_manager != manager ||
              ui_stack_previous_raw_count != raw_count ||
              ui_stack_previous_top != top ||
              ui_stack_previous_top_type != top_type;
    if (!force && !changed)
        return;
    if (ui_stack_previous_valid) {
        if (ui_stack_previous_manager != manager)
            transition = "manager-changed";
        else if (!ui_stack_previous_readable)
            transition = "became-readable";
        else if (raw_count < ui_stack_previous_raw_count)
            transition = "pop-detected";
        else if (raw_count > ui_stack_previous_raw_count)
            transition = "push-observed";
        else if (top != ui_stack_previous_top)
            transition = "top-changed";
        else
            transition = "forced-observation";
    }
    sequence = ui_stack_record_count++;
    if (sequence >= DFU_MANAGED_UI_STACK_MAX_RECORDS)
        return;
    (void)snprintf(detail, sizeof(detail),
                   "sequence=%" PRIu32 " reason=%s manager=%p readable=1"
                   " raw_count=%" PRIu32 " window_count=%d top=%p"
                   " top_type_id=%" PRIuPTR " top_type=%s transition=%s",
                   sequence, reason, (void *)manager, raw_count, window_count,
                   (void *)top, top_type, managed_window_type_name(top_type),
                   transition);
    if (snprintf(detail + strlen(detail), sizeof(detail) - strlen(detail),
                 " timestamp_ns=%" PRIu64 " frame_hint=%" PRIu64,
                 snapshot_timestamp_ns, snapshot_frame_hint) < 0)
        detail[sizeof(detail) - 1] = '\0';
    if (strcmp(transition, "pop-detected") == 0 && top_type == 26u)
        phase24_signal_vidplayer_pop(snapshot_timestamp_ns,
                                     snapshot_frame_hint);
    dfu_diag_emit("managed-ui-stack", detail);
    if (dfu_automated_input_trace_event) {
        (void)snprintf(trace_fields, sizeof(trace_fields),
                       "name=UserInterfaceManager.Stack sequence=%" PRIu32
                       " reason=%s readable=1 raw_count=%" PRIu32
                       " window_count=%d top_present=%d top_type_id=%" PRIuPTR
                       " top_type=%s transition=%s",
                       sequence, reason, raw_count, window_count, top != 0u,
                       top_type, managed_window_type_name(top_type),
                       transition);
        dfu_automated_input_trace_event("UNITY_DFU", "ui-stack",
                                        trace_fields);
    }
    ui_stack_previous_valid = 1;
    ui_stack_previous_readable = 1;
    ui_stack_previous_manager = manager;
    ui_stack_previous_raw_count = raw_count;
    ui_stack_previous_top = top;
    ui_stack_previous_top_type = top_type;
}

static void append_utf16_ascii(char *destination, size_t destination_size,
                               size_t *used, uintptr_t string_object,
                               uint32_t length);

static void append_factory_video_argument(char *destination, size_t size,
                                          size_t *used, uintptr_t args)
{
    uint32_t length = 0;
    uintptr_t string_object = 0;
    uint32_t string_length = 0;

    if (!destination || !used || !args ||
        !read_guest_u32(args + DFU_MANAGED_ARRAY_LENGTH_OFFSET, &length) ||
        length == 0u || length > 8u ||
        !read_guest_pointer(args + DFU_MANAGED_ARRAY_DATA_OFFSET +
                                (uintptr_t)(length - 1u) * sizeof(uintptr_t),
                            &string_object) ||
        !managed_pointer_plausible(string_object) ||
        !read_guest_u32(string_object + DFU_MANAGED_STRING_LENGTH_OFFSET,
                        &string_length))
        return;
    if (*used + 1u < size) {
        (void)snprintf(destination + *used, size - *used,
                       " play_on_start=");
        *used = strlen(destination);
    }
    append_utf16_ascii(destination, size, used, string_object, string_length);
}

static void append_utf16_ascii(char *destination, size_t destination_size,
                               size_t *used, uintptr_t string_object,
                               uint32_t length)
{
    uint32_t bounded = length;

    if (!destination || !used || *used >= destination_size || !string_object)
        return;
    if (bounded > DFU_MANAGED_STARTUP_PROBE_MAX_STRING)
        bounded = DFU_MANAGED_STARTUP_PROBE_MAX_STRING;
    for (uint32_t index = 0; index < bounded; ++index) {
        uint16_t character;
        char output;

        if (!read_guest_bytes(string_object + 0x14u +
                                  (uintptr_t)index * sizeof(character),
                              &character, sizeof(character)))
            break;
        output = character >= 0x20u && character <= 0x7eu
                     ? (char)character
                     : '?';
        if (*used + 1u >= destination_size)
            break;
        destination[(*used)++] = output;
    }
    if (*used < destination_size)
        destination[*used] = '\0';
}

static const char *probe_kind_name(uintptr_t kind)
{
    switch (kind) {
    case DFU_PROBE_SCENE_START:
        return "SceneControl.Start";
    case DFU_PROBE_POST_MESSAGE:
        return "DaggerfallUI.PostMessage";
    case DFU_PROBE_PROCESS_MESSAGES:
        return "DaggerfallUI.ProcessMessages";
    case DFU_PROBE_WIZARD_SETUP:
        return "DaggerfallUnitySetupGameWizard.Setup";
    case DFU_PROBE_OPTIONS_PANEL:
        return "DaggerfallUnitySetupGameWizard.ShowOptionsPanel";
    case DFU_PROBE_START_TITLE_MENU:
        return "StartGameBehaviour.StartTitleMenu";
    case DFU_PROBE_INIT_GAME:
        return "DaggerfallUI.InitGame";
    case DFU_PROBE_PATH_VALIDATED:
        return "DaggerfallUnity.get_IsPathValidated";
    case DFU_PROBE_SHOW_OPTIONS:
        return "SettingsManager.get_ShowOptionsAtStart";
    case DFU_PROBE_PATH_VALIDATED_BRANCH:
        return "SceneControl.Start.IsPathValidatedBranch";
    case DFU_PROBE_SHOW_OPTIONS_BRANCH:
        return "SceneControl.Start.ShowOptionsAtStartBranch";
    case DFU_PROBE_INPUT_ANY_KEY_BRANCH:
        return "SceneControl.Start.InputAnyKeyBranch";
    case DFU_PROBE_SET_SCREEN_RESOLUTION:
        return "Screen.SetResolution";
    case DFU_PROBE_SET_SCREEN_RESOLUTION_RETURN:
        return "SceneControl.Start.SetScreenResolutionReturn";
    case DFU_PROBE_START_WINDOW_SETUP:
        return "DaggerfallStartWindow.Setup";
    case DFU_PROBE_START_NEW_GAME_WIZARD_SETUP:
        return "StartNewGameWizard.Setup";
    case DFU_PROBE_START_NEW_CHARACTER:
        return "StartGameBehaviour.StartNewCharacter";
    case DFU_PROBE_PLAYER_ENTITY_ASSIGN_CHARACTER:
        return "PlayerEntity.AssignCharacter";
    case DFU_PROBE_STATE_START_GAME_HANDLER:
        return "StateManager.StartGameBehaviour.OnStartGame";
    case DFU_PROBE_STREAMING_INIT_PLAYER_TERRAIN:
        return "StreamingWorld.InitPlayerTerrain";
    case DFU_PROBE_STREAMING_UPDATE_LOCATIONS:
        return "StreamingWorld.UpdateLocations";
    case DFU_PROBE_STREAMING_IS_READY:
        return "StreamingWorld.get_IsReady";
    case DFU_PROBE_STREAMING_PLAYER_TERRAIN:
        return "StreamingWorld.get_PlayerTerrainTransform";
    case DFU_PROBE_PLAYER_GPS_CURRENT_MAP_PIXEL:
        return "PlayerGPS.get_CurrentMapPixel";
    case DFU_PROBE_INIT_GAME_PATH_BRANCH:
        return "DaggerfallUI.InitGame.IsPathValidatedBranch";
    case DFU_PROBE_UIWINDOW_FACTORY_GET_INSTANCE:
        return "UIWindowFactory.GetInstance";
    case DFU_PROBE_UI_MANAGER_PUSH_WINDOW:
        return "UserInterfaceManager.PushWindow";
    case DFU_PROBE_DAGGERFALL_UNITY_AWAKE:
        return "DaggerfallUnity.Awake";
    case DFU_PROBE_DAGGERFALL_UNITY_SETUP_ARENA2_PATH:
        return "DaggerfallUnity.SetupArena2Path";
    case DFU_PROBE_UIWINDOW_FACTORY_GET_INSTANCE_WITH_ARGS:
        return "UIWindowFactory.GetInstanceWithArgs";
    case DFU_PROBE_CREATE_CHAR_RACE_SELECT_SETUP:
        return "CreateCharRaceSelect.Setup";
    case DFU_PROBE_CREATE_CHAR_RACE_SELECT_CLICK_HANDLER:
        return "CreateCharRaceSelect.ClickHandler";
    case DFU_PROBE_CONFIRM_RACE_POPUP_ON_BUTTON_CLICK:
        return "ConfirmRacePopup.OnButtonClick";
    case DFU_PROBE_CONFIRM_RACE_POPUP_ON_CANCEL:
        return "ConfirmRacePopup.OnCancel";
    case DFU_PROBE_CREATE_CHAR_GENDER_SELECT_SETUP:
        return "CreateCharGenderSelect.Setup";
    case DFU_PROBE_CREATE_CHAR_CHOOSE_CLASS_GEN_SETUP:
        return "CreateCharChooseClassGen.Setup";
    case DFU_PROBE_CREATE_CHAR_CLASS_SELECT_SETUP:
        return "CreateCharClassSelect.Setup";
    case DFU_PROBE_CREATE_CHAR_CHOOSE_BIO_SETUP:
        return "CreateCharChooseBio.Setup";
    case DFU_PROBE_CREATE_CHAR_NAME_SELECT_SETUP:
        return "CreateCharNameSelect.Setup";
    case DFU_PROBE_CREATE_CHAR_FACE_SELECT_SETUP:
        return "CreateCharFaceSelect.Setup";
    case DFU_PROBE_CREATE_CHAR_ADD_BONUS_STATS_SETUP:
        return "CreateCharAddBonusStats.Setup";
    case DFU_PROBE_CREATE_CHAR_ADD_BONUS_SKILLS_SETUP:
        return "CreateCharAddBonusSkills.Setup";
    case DFU_PROBE_CREATE_CHAR_REFLEX_SELECT_SETUP:
        return "CreateCharReflexSelect.Setup";
    case DFU_PROBE_CREATE_CHAR_SUMMARY_SETUP:
        return "CreateCharSummary.Setup";
    case DFU_PROBE_DAGGERFALL_MESSAGE_BOX_SETUP:
        return "DaggerfallMessageBox.Setup";
    case DFU_PROBE_START_NEW_GAME_WIZARD_SUMMARY_WINDOW_ON_CLOSE:
        return "StartNewGameWizard.SummaryWindow_OnClose";
    case DFU_PROBE_START_NEW_GAME_WIZARD_START_NEW_GAME:
        return "StartNewGameWizard.StartNewGame";
    default:
        return "unknown";
    }
}

static int managed_probe_trace_requested(void)
{
    const char *phase12 = getenv("DFU_PHASE12_TRACE");
    const char *phase13 = getenv("DFU_PHASE13_TRACE");

    return (phase12 && strcmp(phase12, "1") == 0) ||
           (phase13 && strcmp(phase13, "1") == 0);
}

static int process_message_sample(volatile uint32_t *counter,
                                  uint32_t *occurrence)
{
    uint32_t current;

    if (!counter)
        return 1;
    current = __atomic_fetch_add(counter, 1u, __ATOMIC_RELAXED);
    if (occurrence)
        *occurrence = current;
    return current < DFU_MANAGED_STARTUP_PROBE_PROCESS_WARMUP ||
           current % DFU_MANAGED_STARTUP_PROBE_PROCESS_SAMPLE_PERIOD == 0;
}

static int gameplay_probe_counter_index(uintptr_t kind)
{
    if (kind < DFU_PROBE_START_WINDOW_SETUP ||
        kind > DFU_PROBE_PLAYER_GPS_CURRENT_MAP_PIXEL)
        return -1;
    return (int)(kind - DFU_PROBE_START_WINDOW_SETUP);
}

static int gameplay_probe_sample(uintptr_t kind, int is_return,
                                 uint32_t *occurrence)
{
    int index = gameplay_probe_counter_index(kind);
    volatile uint32_t *counter;
    uint32_t current;

    if (index < 0)
        return 1;
    counter = is_return ? &gameplay_return_observation_count[index]
                        : &gameplay_entry_observation_count[index];
    current = __atomic_fetch_add(counter, 1u, __ATOMIC_RELAXED);
    if (occurrence)
        *occurrence = current;
    return current < DFU_MANAGED_STARTUP_PROBE_PROCESS_WARMUP ||
           current % DFU_MANAGED_STARTUP_PROBE_PROCESS_SAMPLE_PERIOD == 0;
}

void dfu_managed_startup_probe_record(uintptr_t original_x0,
                                      uintptr_t original_x1,
                                      uintptr_t kind)
{
    uint32_t sequence;
    uint32_t occurrence = 0;
    long tid;
    char detail[512];
    int written;

    if (dfu_automated_input_note_managed_probe_event)
        dfu_automated_input_note_managed_probe_event(probe_kind_name(kind), 0);
    if (kind == DFU_PROBE_UI_MANAGER_PUSH_WINDOW) {
        ui_manager_pointer = original_x0;
        emit_managed_ui_stack_snapshot(original_x0, "PushWindow.entry", 1);
    } else if (kind == DFU_PROBE_PROCESS_MESSAGES) {
        emit_managed_ui_stack_snapshot(ui_manager_pointer,
                                       "ProcessMessages.entry", 0);
    } else if (kind == DFU_PROBE_START_WINDOW_SETUP) {
        remember_managed_window_type(original_x0, 26u);
        emit_managed_ui_stack_snapshot(ui_manager_pointer,
                                       "StartWindow.Setup.entry", 1);
    } else if (kind == DFU_PROBE_DAGGERFALL_MESSAGE_BOX_SETUP) {
        remember_managed_window_type(original_x0, 0x1001u);
        emit_managed_ui_stack_snapshot(ui_manager_pointer,
                                       "MessageBox.Setup.entry", 1);
    } else if (kind == DFU_PROBE_INIT_GAME) {
        emit_managed_ui_stack_snapshot(ui_manager_pointer, "InitGame.entry", 1);
    }
    if (kind == DFU_PROBE_PROCESS_MESSAGES &&
        !process_message_sample(&process_entry_observation_count,
                                 &occurrence))
        return;
    if (gameplay_probe_counter_index(kind) >= 0 &&
        !gameplay_probe_sample(kind, 0, &occurrence))
        return;
    sequence = __atomic_fetch_add(&probe_record_count, 1u,
                                  __ATOMIC_RELAXED);
    if (sequence >= DFU_MANAGED_STARTUP_PROBE_MAX_RECORDS)
        return;
#ifdef SYS_gettid
    tid = syscall(SYS_gettid);
#else
    tid = (long)getpid();
#endif
    written = snprintf(detail, sizeof(detail),
                       "sequence=%" PRIu32 " tid=%ld event=%s"
                       " x0=%p x1=%p",
                       sequence, tid, probe_kind_name(kind),
                       (void *)original_x0, (void *)original_x1);
    if (written < 0)
        return;
    if ((kind == DFU_PROBE_PATH_VALIDATED ||
         kind == DFU_PROBE_SHOW_OPTIONS) &&
        (size_t)written < sizeof(detail)) {
        unsigned value = 0;
        uintptr_t offset = kind == DFU_PROBE_PATH_VALIDATED ? 33u : 314u;
        size_t used = (size_t)written;

        if (read_guest_u8(original_x0 + offset, &value))
            written += snprintf(detail + written, sizeof(detail) - used,
                                " value=%u", value);
        else
            written += snprintf(detail + written, sizeof(detail) - used,
                                " value=unreadable");
    }
    if (kind == DFU_PROBE_POST_MESSAGE && written > 0 &&
        (size_t)written < sizeof(detail)) {
        uint32_t length = 0;
        char message[DFU_MANAGED_STARTUP_PROBE_MAX_STRING + 1u];
        size_t message_used = 0;

        if (read_guest_u32(original_x0 + 0x10u, &length)) {
            message[0] = '\0';
            append_utf16_ascii(message, sizeof(message), &message_used,
                               original_x0,
                               length);
            if (message_used > 0)
                written += snprintf(detail + written, sizeof(detail) -
                                    (size_t)written,
                                    " message=%s length=%" PRIu32,
                                    message, length);
        }
    }
    if (kind == DFU_PROBE_PROCESS_MESSAGES &&
        written > 0 && (size_t)written < sizeof(detail)) {
        written += snprintf(detail + written, sizeof(detail) - (size_t)written,
                            " occurrence=%" PRIu32, occurrence);
    }
    if ((kind == DFU_PROBE_UIWINDOW_FACTORY_GET_INSTANCE ||
         kind == DFU_PROBE_UIWINDOW_FACTORY_GET_INSTANCE_WITH_ARGS) &&
        written > 0 && (size_t)written < sizeof(detail)) {
        written += snprintf(detail + written, sizeof(detail) - (size_t)written,
                            " window_type=%" PRIuPTR " is_start=%d"
                            " is_vid_player=%d args=%p",
                            original_x0, original_x0 == 26u,
                            original_x0 == 37u, (void *)original_x1);
        if (kind == DFU_PROBE_UIWINDOW_FACTORY_GET_INSTANCE_WITH_ARGS &&
            original_x0 == 37u && (size_t)written < sizeof(detail)) {
            size_t used = (size_t)written;
            append_factory_video_argument(detail, sizeof(detail), &used,
                                          original_x1);
            written = (int)used;
        }
    }
    if (kind == DFU_PROBE_UI_MANAGER_PUSH_WINDOW &&
        written > 0 && (size_t)written < sizeof(detail)) {
        written += snprintf(detail + written, sizeof(detail) - (size_t)written,
                            " window=%p", (void *)original_x1);
    }
    if (gameplay_probe_counter_index(kind) >= 0 &&
        written > 0 && (size_t)written < sizeof(detail)) {
        written += snprintf(detail + written, sizeof(detail) - (size_t)written,
                            " occurrence=%" PRIu32, occurrence);
    }
    dfu_diag_emit("managed-startup-probe", detail);
    if (dfu_automated_input_trace_event) {
        char trace_fields[512];
        int trace_written;

        trace_written = snprintf(trace_fields, sizeof(trace_fields),
                                 "name=%s entry=1", probe_kind_name(kind));
        if (kind == DFU_PROBE_START_TITLE_MENU ||
            kind == DFU_PROBE_INIT_GAME) {
            trace_written += snprintf(
                trace_fields + trace_written,
                sizeof(trace_fields) - (size_t)trace_written,
                " scene_index=1 scene_name=DaggerfallUnityGame"
                " scene_boundary=managed");
        }
        if ((kind == DFU_PROBE_UIWINDOW_FACTORY_GET_INSTANCE ||
             kind == DFU_PROBE_UIWINDOW_FACTORY_GET_INSTANCE_WITH_ARGS) &&
            trace_written > 0 && (size_t)trace_written < sizeof(trace_fields)) {
            trace_written += snprintf(
                trace_fields + trace_written,
                sizeof(trace_fields) - (size_t)trace_written,
                " window_type=%" PRIuPTR " is_start=%d is_vid_player=%d",
                original_x0, original_x0 == 26u, original_x0 == 37u);
            if (kind == DFU_PROBE_UIWINDOW_FACTORY_GET_INSTANCE_WITH_ARGS &&
                original_x0 == 37u &&
                (size_t)trace_written < sizeof(trace_fields)) {
                size_t used = (size_t)trace_written;
                append_factory_video_argument(trace_fields,
                                              sizeof(trace_fields), &used,
                                              original_x1);
            }
        }
        if (kind == DFU_PROBE_POST_MESSAGE && trace_written > 0 &&
            (size_t)trace_written < sizeof(trace_fields)) {
            uint32_t message_length = 0;
            size_t used = (size_t)trace_written;

            if (read_guest_u32(original_x0 + 0x10u, &message_length)) {
                trace_written += snprintf(
                    trace_fields + trace_written,
                    sizeof(trace_fields) - (size_t)trace_written,
                    " message=");
                used = (size_t)trace_written;
                append_utf16_ascii(trace_fields, sizeof(trace_fields), &used,
                                   original_x0, message_length);
            }
        }
        dfu_automated_input_trace_event("UNITY_DFU", "callback-entry",
                                        trace_fields);
    }
}

void dfu_managed_startup_probe_record_with_arg2(uintptr_t original_x0,
                                                uintptr_t original_x1,
                                                uintptr_t original_x2,
                                                uintptr_t kind)
{
    uint32_t sequence;
    long tid;
    char detail[512];

    if (dfu_automated_input_note_managed_probe_event)
        dfu_automated_input_note_managed_probe_event(probe_kind_name(kind), 0);
    sequence = __atomic_fetch_add(&probe_record_count, 1u,
                                  __ATOMIC_RELAXED);
    if (sequence >= DFU_MANAGED_STARTUP_PROBE_MAX_RECORDS)
        return;
#ifdef SYS_gettid
    tid = syscall(SYS_gettid);
#else
    tid = (long)getpid();
#endif
    (void)snprintf(detail, sizeof(detail),
                   "sequence=%" PRIu32 " tid=%ld event=%s"
                   " x0=%p x1=%p arg2=%" PRIuPTR,
                   sequence, tid, probe_kind_name(kind),
                   (void *)original_x0, (void *)original_x1, original_x2);
    dfu_diag_emit("managed-startup-probe", detail);
    if (dfu_automated_input_trace_event) {
        const char *button = "OTHER";
        char trace_fields[224];

        if (kind == DFU_PROBE_CONFIRM_RACE_POPUP_ON_BUTTON_CLICK) {
            if (original_x2 == 3u)
                button = "YES";
            else if (original_x2 == 4u)
                button = "NO";
        }
        (void)snprintf(trace_fields, sizeof(trace_fields),
                       "name=%s arg2=%" PRIuPTR " button=%s%s",
                       probe_kind_name(kind), original_x2, button,
                       kind == DFU_PROBE_CREATE_CHAR_RACE_SELECT_CLICK_HANDLER
                           ? " race_hit_test_arg2=present"
                           : "");
        dfu_automated_input_trace_event("UNITY_DFU", "callback-entry",
                                        trace_fields);
    }
}

static float race_click_bits_to_float(uint32_t bits)
{
    float value;

    memcpy(&value, &bits, sizeof(value));
    return value;
}

void dfu_managed_startup_probe_record_race_click(uintptr_t original_x0,
                                                 uintptr_t original_x1,
                                                 uintptr_t original_x2,
                                                 uint32_t position_x_bits,
                                                 uint32_t position_y_bits,
                                                 uintptr_t kind)
{
    uint32_t sequence;
    long tid;
    float position_x = race_click_bits_to_float(position_x_bits);
    float position_y = race_click_bits_to_float(position_y_bits);
    float unity_x = 0.0f;
    float unity_y = 0.0f;
    float visual_x = 0.0f;
    float visual_y = 0.0f;
    int using_controller = 0;
    int draw_branch = 0;
    int cursor_observed = 0;
    int map_valid = isfinite(position_x) && isfinite(position_y) &&
                    position_x >= (float)INT_MIN &&
                    position_x <= (float)INT_MAX &&
                    position_y >= (float)INT_MIN &&
                    position_y <= (float)INT_MAX;
    int map_x = 0;
    int map_y = 0;
    int64_t offset = -1;
    char detail[768];

    if (dfu_automated_input_note_managed_probe_event)
        dfu_automated_input_note_managed_probe_event(
            probe_kind_name(kind), 0);
    if (map_valid) {
        map_x = (int)position_x;
        map_y = (int)position_y;
        offset = (int64_t)map_y * INT64_C(320) + (int64_t)map_x;
    }
    if (dfu_input_observation_probe_get_last_cursor)
        cursor_observed = dfu_input_observation_probe_get_last_cursor(
            &unity_x, &unity_y, &visual_x, &visual_y, &using_controller,
            &draw_branch);
    sequence = __atomic_fetch_add(&probe_record_count, 1u,
                                  __ATOMIC_RELAXED);
    if (sequence >= DFU_MANAGED_STARTUP_PROBE_MAX_RECORDS)
        return;
#ifdef SYS_gettid
    tid = syscall(SYS_gettid);
#else
    tid = (long)getpid();
#endif
    (void)snprintf(
        detail, sizeof(detail),
        "sequence=%" PRIu32 " tid=%ld event=%s"
        " x0=%p x1=%p method_info=%p"
        " position=%.3f,%.3f panel_local=%.3f,%.3f"
        " race_map=%d,%d offset=%" PRId64
        " position_bits=0x%08" PRIx32 ",0x%08" PRIx32
        " cursor_observed=%d vector2_preserved=1",
        sequence, tid, probe_kind_name(kind), (void *)original_x0,
        (void *)original_x1, (void *)original_x2, (double)position_x,
        (double)position_y, (double)position_x, (double)position_y, map_x,
        map_y, offset, position_x_bits, position_y_bits, cursor_observed);
    if (cursor_observed && strlen(detail) < sizeof(detail))
        (void)snprintf(detail + strlen(detail), sizeof(detail) - strlen(detail),
                       " visual_cursor=%.3f,%.3f unity_pointer=%.3f,%.3f"
                       " controller=%d drawn=%d",
                       (double)visual_x, (double)visual_y, (double)unity_x,
                       (double)unity_y, using_controller, draw_branch);
    dfu_diag_emit("managed-startup-probe", detail);
    if (dfu_automated_input_trace_event) {
        char trace_fields[512];

        (void)snprintf(
            trace_fields, sizeof(trace_fields),
            "name=%s position=%.3f,%.3f panel_local=%.3f,%.3f"
            " race_map_x=%d race_map_y=%d offset=%" PRId64
            " hit_test=not-observed region_id=not-observed"
            " vector2_preserved=1 cursor_observed=%d",
            probe_kind_name(kind), (double)position_x, (double)position_y,
            (double)position_x, (double)position_y, map_x, map_y, offset,
            cursor_observed);
        if (cursor_observed && strlen(trace_fields) < sizeof(trace_fields))
            (void)snprintf(
                trace_fields + strlen(trace_fields),
                sizeof(trace_fields) - strlen(trace_fields),
                " visual_cursor=%.3f,%.3f unity_pointer=%.3f,%.3f"
                " controller=%d drawn=%d",
                (double)visual_x, (double)visual_y, (double)unity_x,
                (double)unity_y, using_controller, draw_branch);
        dfu_automated_input_trace_event("UNITY_DFU", "callback-entry",
                                        trace_fields);
    }
}

void dfu_managed_startup_probe_record_return(uintptr_t result,
                                             uintptr_t secondary_result,
                                             uintptr_t kind,
                                             uintptr_t receiver)
{
    uint32_t sequence;
    uint32_t occurrence = 0;
    long tid;
    char detail[512];

    if (dfu_automated_input_note_managed_probe_event)
        dfu_automated_input_note_managed_probe_event(probe_kind_name(kind), 1);
    if (dfu_automated_input_note_managed_probe_return)
        dfu_automated_input_note_managed_probe_return(probe_kind_name(kind),
                                                      result);
    if (kind == DFU_PROBE_UIWINDOW_FACTORY_GET_INSTANCE ||
        kind == DFU_PROBE_UIWINDOW_FACTORY_GET_INSTANCE_WITH_ARGS) {
        remember_managed_window_type(result, receiver);
    } else if (kind == DFU_PROBE_UI_MANAGER_PUSH_WINDOW) {
        ui_manager_pointer = receiver;
        emit_managed_ui_stack_snapshot(receiver, "PushWindow.return", 1);
    } else if (kind == DFU_PROBE_PROCESS_MESSAGES) {
        emit_managed_ui_stack_snapshot(ui_manager_pointer,
                                       "ProcessMessages.return", 0);
    } else if (kind == DFU_PROBE_START_WINDOW_SETUP) {
        remember_managed_window_type(receiver, 26u);
        emit_managed_ui_stack_snapshot(ui_manager_pointer,
                                       "StartWindow.Setup.return", 1);
    } else if (kind == DFU_PROBE_DAGGERFALL_MESSAGE_BOX_SETUP) {
        remember_managed_window_type(receiver, 0x1001u);
        emit_managed_ui_stack_snapshot(ui_manager_pointer,
                                       "MessageBox.Setup.return", 1);
    } else if (kind == DFU_PROBE_INIT_GAME) {
        emit_managed_ui_stack_snapshot(ui_manager_pointer, "InitGame.return", 1);
    }
    if (dfu_automated_input_trace_event &&
        managed_probe_trace_requested()) {
        char trace_fields[512];
        int trace_written;

        trace_written = snprintf(
            trace_fields, sizeof(trace_fields),
            "name=%s result_nonzero=%d secondary_nonzero=%d receiver_nonzero=%d",
            probe_kind_name(kind), result != 0u, secondary_result != 0u,
            receiver != 0u);
        if ((kind == DFU_PROBE_UIWINDOW_FACTORY_GET_INSTANCE ||
             kind == DFU_PROBE_UIWINDOW_FACTORY_GET_INSTANCE_WITH_ARGS) &&
            trace_written > 0 && (size_t)trace_written < sizeof(trace_fields)) {
            trace_written += snprintf(
                trace_fields + trace_written,
                sizeof(trace_fields) - (size_t)trace_written,
                " window_type=%" PRIuPTR " is_start=%d is_vid_player=%d",
                receiver, receiver == 26u, receiver == 37u);
        }
        dfu_automated_input_trace_event("UNITY_DFU", "callback-return",
                                        trace_fields);
    }
    if (kind == DFU_PROBE_PROCESS_MESSAGES &&
        !process_message_sample(&process_return_observation_count,
                                 &occurrence))
        return;
    if (gameplay_probe_counter_index(kind) >= 0 &&
        !gameplay_probe_sample(kind, 1, &occurrence))
        return;
    sequence = __atomic_fetch_add(&probe_record_count, 1u,
                                  __ATOMIC_RELAXED);
    if (sequence >= DFU_MANAGED_STARTUP_PROBE_MAX_RECORDS)
        return;
#ifdef SYS_gettid
    tid = syscall(SYS_gettid);
#else
    tid = (long)getpid();
#endif
    (void)snprintf(detail, sizeof(detail),
                   "sequence=%" PRIu32 " tid=%ld event=%s.return"
                   " x0=%p x1=%p receiver=%p",
                   sequence, tid, probe_kind_name(kind), (void *)result,
                   (void *)secondary_result, (void *)receiver);
    if (kind == DFU_PROBE_PROCESS_MESSAGES &&
        (size_t)strlen(detail) < sizeof(detail)) {
        size_t used = strlen(detail);
        (void)snprintf(detail + used, sizeof(detail) - used,
                       " occurrence=%" PRIu32, occurrence);
    }
    if (gameplay_probe_counter_index(kind) >= 0 &&
        (size_t)strlen(detail) < sizeof(detail)) {
        size_t used = strlen(detail);
        (void)snprintf(detail + used, sizeof(detail) - used,
                       " occurrence=%" PRIu32, occurrence);
    }
    dfu_diag_emit("managed-startup-probe", detail);
}

void dfu_managed_startup_probe_record_branch(uintptr_t condition,
                                             uintptr_t kind)
{
    uint32_t sequence;
    long tid;
    const char *destination = "unknown";
    int taken = 0;
    char detail[512];

    switch (kind) {
    case DFU_PROBE_PATH_VALIDATED_BRANCH:
        taken = condition == 0;
        destination = "wizard";
        break;
    case DFU_PROBE_SHOW_OPTIONS_BRANCH:
        taken = condition != 0;
        destination = "wizard";
        break;
    case DFU_PROBE_INPUT_ANY_KEY_BRANCH:
        taken = (condition & 1u) == 0;
        destination = "game";
        break;
    case DFU_PROBE_INIT_GAME_PATH_BRANCH:
        taken = condition == 0;
        destination = "return-without-start-window";
        break;
    default:
        break;
    }

    sequence = __atomic_fetch_add(&probe_record_count, 1u,
                                  __ATOMIC_RELAXED);
    if (sequence >= DFU_MANAGED_STARTUP_PROBE_MAX_RECORDS)
        return;
#ifdef SYS_gettid
    tid = syscall(SYS_gettid);
#else
    tid = (long)getpid();
#endif
    (void)snprintf(detail, sizeof(detail),
                   "sequence=%" PRIu32 " tid=%ld event=%s"
                   " condition=%" PRIuPTR " taken=%d target=%s",
                   sequence, tid, probe_kind_name(kind), condition, taken,
                   destination);
    dfu_diag_emit("managed-startup-probe", detail);
}

void dfu_managed_startup_probe_record_resolution(uintptr_t width,
                                                 uintptr_t height,
                                                 uintptr_t fullscreen_mode,
                                                 uintptr_t refresh_rate)
{
    uint32_t sequence;
    long tid;
    char detail[512];

    sequence = __atomic_fetch_add(&probe_record_count, 1u,
                                  __ATOMIC_RELAXED);
    if (sequence >= DFU_MANAGED_STARTUP_PROBE_MAX_RECORDS)
        return;
#ifdef SYS_gettid
    tid = syscall(SYS_gettid);
#else
    tid = (long)getpid();
#endif
    (void)snprintf(detail, sizeof(detail),
                   "sequence=%" PRIu32 " tid=%ld event=%s"
                   " width=%" PRIuPTR " height=%" PRIuPTR
                   " fullscreen_mode=%" PRIuPTR " refresh_rate=%" PRIuPTR,
                   sequence, tid, probe_kind_name(DFU_PROBE_SET_SCREEN_RESOLUTION),
                   width, height, fullscreen_mode, refresh_rate);
    dfu_diag_emit("managed-startup-probe", detail);
    if (dfu_automated_input_trace_event &&
        managed_probe_trace_requested()) {
        char trace_fields[320];

        (void)snprintf(trace_fields, sizeof(trace_fields),
                       "name=Screen.SetResolution width=%" PRIuPTR
                       " height=%" PRIuPTR " fullscreen_mode=%" PRIuPTR
                       " refresh_rate=%" PRIuPTR,
                       width, height, fullscreen_mode, refresh_rate);
        dfu_automated_input_trace_event("UNITY_DFU", "resolution-apply",
                                        trace_fields);
    }
}

nxloader_result dfu_managed_startup_probe_arm(const char *module_path,
                                              nxloader_module *module)
{
    if (!dfu_managed_startup_probe_requested())
        return NXLOADER_OK;
    if (!module_basename_is_libil2cpp(module_path) || !module)
        return NXLOADER_EINVAL;
    if (!dfu_file_build_id_matches(
            module_path, DFU_MANAGED_STARTUP_PROBE_BUILD_ID)) {
        dfu_diag_emit("managed-startup-probe", "build-id-mismatch");
        return NXLOADER_EUNSUPPORTED;
    }

    for (size_t index = 0;
         index < sizeof(probe_targets) / sizeof(probe_targets[0]); ++index) {
        unsigned char *target = nxloader_module_vma_to_pointer(
            module, probe_targets[index].vma,
            probe_targets[index].guard_size);

        if (!target || memcmp(target, probe_targets[index].guard,
                              probe_targets[index].guard_size) != 0) {
            char detail[192];
            (void)snprintf(detail, sizeof(detail),
                           "guard-failed event=%s vma=0x%llx",
                           probe_targets[index].name,
                           (unsigned long long)probe_targets[index].vma);
            dfu_diag_emit("managed-startup-probe", detail);
            return NXLOADER_EBOUNDS;
        }
        *probe_targets[index].continuation =
            (uintptr_t)target + sizeof(uint32_t);
    }

    {
        unsigned char *target = nxloader_module_vma_to_pointer(
            module, resolution_target.vma, resolution_target.guard_size);

        if (!target || memcmp(target, resolution_target.guard,
                              resolution_target.guard_size) != 0) {
            char detail[192];
            (void)snprintf(detail, sizeof(detail),
                           "guard-failed event=%s vma=0x%llx",
                           resolution_target.name,
                           (unsigned long long)resolution_target.vma);
            dfu_diag_emit("managed-startup-probe", detail);
            return NXLOADER_EBOUNDS;
        }
        *resolution_target.continuation =
            (uintptr_t)target + sizeof(uint32_t);
    }

    for (size_t index = 0;
         index < sizeof(branch_targets) / sizeof(branch_targets[0]); ++index) {
        unsigned char *target = nxloader_module_vma_to_pointer(
            module, branch_targets[index].vma,
            branch_targets[index].guard_size);

        if (!target || memcmp(target, branch_targets[index].guard,
                              branch_targets[index].guard_size) != 0) {
            char detail[192];
            (void)snprintf(detail, sizeof(detail),
                           "guard-failed event=%s vma=0x%llx",
                           branch_targets[index].name,
                           (unsigned long long)branch_targets[index].vma);
            dfu_diag_emit("managed-startup-probe", detail);
            return NXLOADER_EBOUNDS;
        }
        *branch_targets[index].continuation =
            (uintptr_t)target + sizeof(uint32_t);
        *branch_targets[index].taken_target =
            (uintptr_t)target + branch_targets[index].taken_delta;
    }

    for (size_t index = 0;
         index < sizeof(probe_targets) / sizeof(probe_targets[0]); ++index) {
        unsigned char *target = nxloader_module_vma_to_pointer(
            module, probe_targets[index].vma,
            probe_targets[index].guard_size);
        nxloader_result result = nxloader_module_install_hook(
            module, (uintptr_t)target,
            (uintptr_t)probe_targets[index].entry, sizeof(uint32_t));

        if (result != NXLOADER_OK) {
            char detail[192];
            (void)snprintf(detail, sizeof(detail),
                           "hook-failed event=%s vma=0x%llx result=%d",
                           probe_targets[index].name,
                           (unsigned long long)probe_targets[index].vma,
                           result);
            dfu_diag_emit("managed-startup-probe", detail);
            return result;
        }
    }

    {
        unsigned char *target = nxloader_module_vma_to_pointer(
            module, resolution_target.vma, resolution_target.guard_size);
        nxloader_result result = nxloader_module_install_hook(
            module, (uintptr_t)target, (uintptr_t)resolution_target.entry,
            sizeof(uint32_t));

        if (result != NXLOADER_OK) {
            char detail[192];
            (void)snprintf(detail, sizeof(detail),
                           "hook-failed event=%s vma=0x%llx result=%d",
                           resolution_target.name,
                           (unsigned long long)resolution_target.vma,
                           result);
            dfu_diag_emit("managed-startup-probe", detail);
            return result;
        }
    }

    for (size_t index = 0;
         index < sizeof(branch_targets) / sizeof(branch_targets[0]); ++index) {
        unsigned char *target = nxloader_module_vma_to_pointer(
            module, branch_targets[index].vma,
            branch_targets[index].guard_size);
        nxloader_result result = nxloader_module_install_hook(
            module, (uintptr_t)target, (uintptr_t)branch_targets[index].entry,
            sizeof(uint32_t));

        if (result != NXLOADER_OK) {
            char detail[192];
            (void)snprintf(detail, sizeof(detail),
                           "hook-failed event=%s vma=0x%llx result=%d",
                           branch_targets[index].name,
                           (unsigned long long)branch_targets[index].vma,
                           result);
            dfu_diag_emit("managed-startup-probe", detail);
            return result;
        }
    }
    dfu_diag_emit("managed-startup-probe",
                  "armed build-id=cc72326dbdd256d9043b0690a3da85eea77f0cda"
                  " entries=46 returns=42 branches=4 resolution=1"
                  " race-callback-probes=3"
                  " records=256 process-sampling=8+120"
                  " guards=byte-exact");
    return NXLOADER_OK;
}

#else

void dfu_managed_startup_probe_record(uintptr_t original_x0,
                                      uintptr_t original_x1,
                                      uintptr_t kind)
{
    (void)original_x0;
    (void)original_x1;
    (void)kind;
}

void dfu_managed_startup_probe_record_with_arg2(uintptr_t original_x0,
                                                uintptr_t original_x1,
                                                uintptr_t original_x2,
                                                uintptr_t kind)
{
    (void)original_x0;
    (void)original_x1;
    (void)original_x2;
    (void)kind;
}

void dfu_managed_startup_probe_record_race_click(uintptr_t original_x0,
                                                 uintptr_t original_x1,
                                                 uintptr_t original_x2,
                                                 uint32_t position_x_bits,
                                                 uint32_t position_y_bits,
                                                 uintptr_t kind)
{
    (void)original_x0;
    (void)original_x1;
    (void)original_x2;
    (void)position_x_bits;
    (void)position_y_bits;
    (void)kind;
}

void dfu_managed_startup_probe_record_return(uintptr_t result,
                                             uintptr_t secondary_result,
                                             uintptr_t kind,
                                             uintptr_t receiver)
{
    (void)result;
    (void)secondary_result;
    (void)kind;
    (void)receiver;
}

void dfu_managed_startup_probe_record_branch(uintptr_t condition,
                                             uintptr_t kind)
{
    (void)condition;
    (void)kind;
}

void dfu_managed_startup_probe_record_resolution(uintptr_t width,
                                                 uintptr_t height,
                                                 uintptr_t fullscreen_mode,
                                                 uintptr_t refresh_rate)
{
    (void)width;
    (void)height;
    (void)fullscreen_mode;
    (void)refresh_rate;
}

nxloader_result dfu_managed_startup_probe_arm(const char *module_path,
                                              nxloader_module *module)
{
    (void)module_path;
    (void)module;
    if (dfu_managed_startup_probe_requested()) {
        dfu_diag_emit("managed-startup-probe", "requested-but-not-aarch64");
        return NXLOADER_EARCH;
    }
    return NXLOADER_OK;
}

#endif
