/* SPDX-License-Identifier: GPL-3.0-or-later */

#define _GNU_SOURCE
#include "dfu_controller_profiles.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/inotify.h>
#include <time.h>
#include <unistd.h>

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

#define DFU_PROFILE_FILE_SUFFIX ".profile"
#define DFU_PROFILE_FILE_LIMIT 65536u
#define DFU_PROFILE_TEMP_MAX 128u
#define DFU_PROFILE_DIRECTORY_MODE 0700
#define DFU_PROFILE_FILE_MODE 0600

static const char *const control_names[DFU_CONTROLLER_CONTROL_COUNT] = {
    "FN", "A", "B", "X", "Y", "L1", "R1", "SELECT", "START",
    "L3", "R3", "UP", "DOWN", "LEFT", "RIGHT",
};

static const char *const action_ids[DFU_CONTROLLER_ACTION_COUNT] = {
    "activate", "cast_spell", "ready_weapon", "jump", "auto_run",
    "switch_hand", "select_escape", "start_rest", "crouch", "transport",
    "character_sheet", "status", "automap", "travel_map",
    "performance_osd", "console_osk", "osd_previous_page",
    "osd_next_page", "osd_freeze", "select_start_exit",
    "optimization_manager",
};

static const char *const action_names[DFU_CONTROLLER_ACTION_COUNT] = {
    "Activate", "Cast Spell", "Ready Weapon", "Jump", "Auto Run",
    "Switch Hand", "Select / Escape", "Start / Rest", "Crouch",
    "Transport", "Character Sheet", "Status", "Automap", "Travel Map",
    "Performance OSD", "Console / OSK", "OSD Previous Page",
    "OSD Next Page", "OSD Freeze", "Select + Start Exit",
    "Optimization Manager",
};

static unsigned long long unique_counter;

static int parse_profile_file(const char *path, const char *expected_id,
                              dfu_controller_profile *profile,
                              int *unsupported_version);
static int append_suffix(const char *id, char *output, size_t output_size);

const char *dfu_controller_control_name(dfu_controller_control control)
{
    if ((unsigned)control >= DFU_CONTROLLER_CONTROL_COUNT)
        return NULL;
    return control_names[control];
}

const char *dfu_controller_action_name(dfu_controller_action action)
{
    if ((unsigned)action >= DFU_CONTROLLER_ACTION_COUNT)
        return NULL;
    return action_names[action];
}

int dfu_controller_control_parse(const char *name,
                                dfu_controller_control *control)
{
    if (!name || !control)
        return -1;
    for (unsigned i = 0; i < DFU_CONTROLLER_CONTROL_COUNT; ++i) {
        if (strcmp(name, control_names[i]) == 0) {
            *control = (dfu_controller_control)i;
            return 0;
        }
    }
    return -1;
}

int dfu_controller_action_parse(const char *name,
                                dfu_controller_action *action)
{
    if (!name || !action)
        return -1;
    for (unsigned i = 0; i < DFU_CONTROLLER_ACTION_COUNT; ++i) {
        if (strcmp(name, action_ids[i]) == 0) {
            *action = (dfu_controller_action)i;
            return 0;
        }
    }
    return -1;
}

static void chord_clear(dfu_controller_chord *chord)
{
    if (chord)
        memset(chord, 0, sizeof(*chord));
}

static int chord_valid(const dfu_controller_chord *chord)
{
    if (!chord || chord->count > DFU_CONTROLLER_PROFILE_MAX_CHORD)
        return 0;
    for (unsigned i = 0; i < chord->count; ++i) {
        if (chord->controls[i] >= DFU_CONTROLLER_CONTROL_COUNT)
            return 0;
        if (i && chord->controls[i - 1u] >= chord->controls[i])
            return 0;
    }
    return 1;
}

int dfu_controller_chord_make(dfu_controller_chord *chord,
                              const uint8_t *controls, size_t count)
{
    uint64_t mask = 0;

    if (!chord || count > DFU_CONTROLLER_PROFILE_MAX_CHORD ||
        (count && !controls))
        return -1;
    chord_clear(chord);
    for (size_t i = 0; i < count; ++i) {
        unsigned control = controls[i];
        if (control >= DFU_CONTROLLER_CONTROL_COUNT)
            return -1;
        mask |= UINT64_C(1) << control;
    }
    for (unsigned control = 0; control < DFU_CONTROLLER_CONTROL_COUNT;
         ++control) {
        if ((mask & (UINT64_C(1) << control)) != 0u)
            chord->controls[chord->count++] = (uint8_t)control;
    }
    return 0;
}

int dfu_controller_chord_equal(const dfu_controller_chord *left,
                               const dfu_controller_chord *right)
{
    if (!chord_valid(left) || !chord_valid(right) ||
        left->count != right->count)
        return 0;
    return memcmp(left->controls, right->controls, left->count) == 0;
}

int dfu_controller_chord_format(const dfu_controller_chord *chord,
                                char *output, size_t output_size)
{
    size_t used = 0;

    if (!chord_valid(chord) || !output || output_size == 0u)
        return -1;
    output[0] = '\0';
    if (chord->count == 0u) {
        if (output_size < sizeof("NONE"))
            return -1;
        memcpy(output, "NONE", sizeof("NONE"));
        return 0;
    }
    for (unsigned i = 0; i < chord->count; ++i) {
        const char *name = control_names[chord->controls[i]];
        int amount = snprintf(output + used, output_size - used, "%s%s",
                              i ? "+" : "", name);
        if (amount < 0 || (size_t)amount >= output_size - used)
            return -1;
        used += (size_t)amount;
    }
    return 0;
}

int dfu_controller_chord_parse(const char *text,
                               dfu_controller_chord *chord)
{
    char local[DFU_CONTROLLER_CONTROL_COUNT * 8u];
    uint8_t controls[DFU_CONTROLLER_PROFILE_MAX_CHORD];
    size_t count = 0;
    char *cursor;

    if (!text || !chord || strlen(text) >= sizeof(local))
        return -1;
    if (strcmp(text, "NONE") == 0 || strcmp(text, "-") == 0) {
        chord_clear(chord);
        return 0;
    }
    memcpy(local, text, strlen(text) + 1u);
    cursor = local;
    while (cursor && *cursor) {
        char *next = strchr(cursor, '+');
        dfu_controller_control control;
        if (next)
            *next++ = '\0';
        if (count >= DFU_CONTROLLER_PROFILE_MAX_CHORD || !*cursor ||
            dfu_controller_control_parse(cursor, &control) != 0)
            return -1;
        controls[count++] = (uint8_t)control;
        cursor = next;
    }
    return dfu_controller_chord_make(chord, controls, count);
}

static void chord_set_one(dfu_controller_chord *chord,
                          dfu_controller_control control)
{
    uint8_t value = (uint8_t)control;
    (void)dfu_controller_chord_make(chord, &value, 1u);
}

static void chord_set_two(dfu_controller_chord *chord,
                          dfu_controller_control first,
                          dfu_controller_control second)
{
    const uint8_t values[] = {(uint8_t)first, (uint8_t)second};
    (void)dfu_controller_chord_make(chord, values, 2u);
}

void dfu_controller_profile_default(dfu_controller_profile *profile)
{
    static const dfu_controller_control single_controls[] = {
        DFU_CONTROLLER_CONTROL_A,
        DFU_CONTROLLER_CONTROL_B,
        DFU_CONTROLLER_CONTROL_X,
        DFU_CONTROLLER_CONTROL_Y,
        DFU_CONTROLLER_CONTROL_L1,
        DFU_CONTROLLER_CONTROL_R1,
        DFU_CONTROLLER_CONTROL_SELECT,
        DFU_CONTROLLER_CONTROL_START,
        DFU_CONTROLLER_CONTROL_L3,
        DFU_CONTROLLER_CONTROL_R3,
        DFU_CONTROLLER_CONTROL_UP,
        DFU_CONTROLLER_CONTROL_DOWN,
        DFU_CONTROLLER_CONTROL_LEFT,
        DFU_CONTROLLER_CONTROL_RIGHT,
    };

    if (!profile)
        return;
    memset(profile, 0, sizeof(*profile));
    (void)snprintf(profile->id, sizeof(profile->id), "%s",
                   DFU_CONTROLLER_PROFILE_DEFAULT_ID);
    (void)snprintf(profile->name, sizeof(profile->name), "%s",
                   DFU_CONTROLLER_PROFILE_DEFAULT_NAME);
    for (unsigned i = 0; i < sizeof(single_controls) /
                                sizeof(single_controls[0]); ++i)
        chord_set_one(&profile->bindings[i], single_controls[i]);

    chord_set_two(&profile->bindings[DFU_CONTROLLER_ACTION_PERFORMANCE_OSD],
                  DFU_CONTROLLER_CONTROL_FN, DFU_CONTROLLER_CONTROL_X);
    chord_set_two(&profile->bindings[DFU_CONTROLLER_ACTION_CONSOLE_OSK],
                  DFU_CONTROLLER_CONTROL_FN, DFU_CONTROLLER_CONTROL_Y);
    chord_set_two(
        &profile->bindings[DFU_CONTROLLER_ACTION_OSD_PREVIOUS_PAGE],
        DFU_CONTROLLER_CONTROL_FN, DFU_CONTROLLER_CONTROL_L1);
    chord_set_two(&profile->bindings[DFU_CONTROLLER_ACTION_OSD_NEXT_PAGE],
                  DFU_CONTROLLER_CONTROL_FN, DFU_CONTROLLER_CONTROL_R1);
    chord_set_two(&profile->bindings[DFU_CONTROLLER_ACTION_OSD_FREEZE],
                  DFU_CONTROLLER_CONTROL_FN, DFU_CONTROLLER_CONTROL_START);
    chord_set_two(&profile->bindings[DFU_CONTROLLER_ACTION_SELECT_START_EXIT],
                  DFU_CONTROLLER_CONTROL_SELECT,
                  DFU_CONTROLLER_CONTROL_START);
    chord_set_two(
        &profile->bindings[DFU_CONTROLLER_ACTION_OPTIMIZATION_MANAGER],
        DFU_CONTROLLER_CONTROL_FN, DFU_CONTROLLER_CONTROL_SELECT);
}

int dfu_controller_profile_bindings_equal(
    const dfu_controller_profile *left,
    const dfu_controller_profile *right)
{
    if (!left || !right)
        return 0;
    for (unsigned action = 0; action < DFU_CONTROLLER_ACTION_COUNT; ++action) {
        if (!dfu_controller_chord_equal(&left->bindings[action],
                                        &right->bindings[action]))
            return 0;
    }
    return 1;
}

static uint64_t chord_mask(const dfu_controller_chord *chord)
{
    uint64_t mask = 0;
    if (!chord_valid(chord))
        return 0;
    for (unsigned i = 0; i < chord->count; ++i)
        mask |= UINT64_C(1) << chord->controls[i];
    return mask;
}

static void profile_input_emit(dfu_controller_profile_input *input,
                               dfu_controller_action action, int down)
{
    if (input && input->dispatch)
        input->dispatch(input->opaque, action, down != 0);
}

static int profile_input_has_superset(
    const dfu_controller_profile_input *input, uint64_t mask)
{
    unsigned count = (unsigned)__builtin_popcountll(mask);

    for (unsigned action = 0; action < DFU_CONTROLLER_ACTION_COUNT; ++action) {
        const dfu_controller_chord *chord = &input->profile.bindings[action];
        uint64_t candidate = chord_mask(chord);
        if (chord->count > count && (candidate & mask) == mask)
            return 1;
    }
    return 0;
}

static size_t profile_input_exact_actions(
    const dfu_controller_profile_input *input, uint64_t mask,
    dfu_controller_action *actions)
{
    dfu_controller_chord captured;
    uint8_t controls[DFU_CONTROLLER_CONTROL_COUNT];
    size_t control_count = 0;
    size_t action_count = 0;

    for (unsigned control = 0; control < DFU_CONTROLLER_CONTROL_COUNT;
         ++control) {
        if ((mask & (UINT64_C(1) << control)) != 0u)
            controls[control_count++] = (uint8_t)control;
    }
    if (dfu_controller_chord_make(&captured, controls, control_count) != 0)
        return 0;
    for (unsigned action = 0; action < DFU_CONTROLLER_ACTION_COUNT; ++action) {
        if (dfu_controller_chord_equal(&input->profile.bindings[action],
                                       &captured))
            actions[action_count++] = (dfu_controller_action)action;
    }
    return action_count;
}

static void profile_input_activate_actions(
    dfu_controller_profile_input *input, const dfu_controller_action *actions,
    size_t action_count, uint64_t mask)
{
    uint64_t held = input->physical_mask & mask;

    for (size_t i = 0; i < action_count; ++i) {
        dfu_controller_action action = actions[i];
        uint32_t action_bit = UINT32_C(1) << (unsigned)action;
        if ((input->active_actions & action_bit) != 0u)
            continue;
        input->active_actions |= action_bit;
        input->active_masks[action] = mask;
        profile_input_emit(input, action, 1);
        if (held != mask) {
            input->active_actions &= ~action_bit;
            input->active_masks[action] = 0u;
            profile_input_emit(input, action, 0);
        }
    }
}

static void profile_input_resolve_pending(
    dfu_controller_profile_input *input, int grace_expired)
{
    dfu_controller_action actions[DFU_CONTROLLER_ACTION_COUNT];
    size_t action_count;
    uint64_t mask;

    if (!input || input->pending_mask == 0u)
        return;
    mask = input->pending_mask;
    action_count = profile_input_exact_actions(input, mask, actions);
    if (action_count != 0u) {
        if (!grace_expired && profile_input_has_superset(input, mask))
            return;
        input->pending_mask = 0u;
        input->pending_deadline_ns = 0u;
        profile_input_activate_actions(input, actions, action_count, mask);
        return;
    }
    if (!grace_expired)
        return;

    /* No complete chord arrived before the grace deadline. Replay each
     * buffered single binding in order, balancing short presses as taps. */
    input->pending_mask = 0u;
    input->pending_deadline_ns = 0u;
    for (unsigned control = 0; control < DFU_CONTROLLER_CONTROL_COUNT;
         ++control) {
        uint64_t bit = UINT64_C(1) << control;
        if ((mask & bit) == 0u)
            continue;
        for (unsigned action = 0; action < DFU_CONTROLLER_ACTION_COUNT;
             ++action) {
            const dfu_controller_chord *binding =
                &input->profile.bindings[action];
            uint32_t action_bit = UINT32_C(1) << action;
            if (binding->count != 1u || binding->controls[0] != control ||
                (input->active_actions & action_bit) != 0u)
                continue;
            input->active_actions |= action_bit;
            input->active_masks[action] = bit;
            profile_input_emit(input, (dfu_controller_action)action, 1);
            if ((input->physical_mask & bit) == 0u) {
                input->active_actions &= ~action_bit;
                input->active_masks[action] = 0u;
                profile_input_emit(input, (dfu_controller_action)action, 0);
            }
        }
    }
}

void dfu_controller_profile_input_init(
    dfu_controller_profile_input *input,
    const dfu_controller_profile *profile,
    dfu_controller_profile_action_fn dispatch, void *opaque)
{
    if (!input)
        return;
    memset(input, 0, sizeof(*input));
    if (profile)
        input->profile = *profile;
    else
        dfu_controller_profile_default(&input->profile);
    input->dispatch = dispatch;
    input->opaque = opaque;
}

void dfu_controller_profile_input_tick(
    dfu_controller_profile_input *input, uint64_t now_ns)
{
    if (!input || input->pending_mask == 0u ||
        now_ns < input->pending_deadline_ns)
        return;
    profile_input_resolve_pending(input, 1);
}

void dfu_controller_profile_input_button(
    dfu_controller_profile_input *input,
    dfu_controller_control control, int down, uint64_t now_ns)
{
    uint64_t bit;
    int was_down;

    if (!input || (unsigned)control >= DFU_CONTROLLER_CONTROL_COUNT ||
        now_ns == 0u)
        return;
    dfu_controller_profile_input_tick(input, now_ns);
    bit = UINT64_C(1) << control;
    was_down = (input->physical_mask & bit) != 0u;
    down = down != 0;
    if (was_down == down)
        return;
    if (down)
        input->physical_mask |= bit;
    else
        input->physical_mask &= ~bit;

    if (down) {
        if (input->pending_mask != 0u) {
            input->pending_mask |= bit;
            profile_input_resolve_pending(input, 0);
        } else if (profile_input_has_superset(input, bit)) {
            input->pending_mask = bit;
            input->pending_deadline_ns =
                now_ns + DFU_CONTROLLER_PROFILE_CHORD_GRACE_NS;
            profile_input_resolve_pending(input, 0);
        } else {
            for (unsigned action = 0; action < DFU_CONTROLLER_ACTION_COUNT;
                 ++action) {
                const dfu_controller_chord *binding =
                    &input->profile.bindings[action];
                uint32_t action_bit = UINT32_C(1) << action;
                if (binding->count != 1u || binding->controls[0] != control ||
                    (input->active_actions & action_bit) != 0u)
                    continue;
                input->active_actions |= action_bit;
                input->active_masks[action] = bit;
                profile_input_emit(input, (dfu_controller_action)action, 1);
            }
        }
        return;
    }

    for (unsigned action = 0; action < DFU_CONTROLLER_ACTION_COUNT; ++action) {
        uint32_t action_bit = UINT32_C(1) << action;
        if ((input->active_actions & action_bit) == 0u ||
            (input->active_masks[action] & bit) == 0u)
            continue;
        input->active_actions &= ~action_bit;
        input->active_masks[action] = 0u;
        profile_input_emit(input, (dfu_controller_action)action, 0);
    }
}

void dfu_controller_profile_input_reset(
    dfu_controller_profile_input *input)
{
    if (!input)
        return;
    for (unsigned action = 0; action < DFU_CONTROLLER_ACTION_COUNT; ++action) {
        uint32_t action_bit = UINT32_C(1) << action;
        if ((input->active_actions & action_bit) != 0u)
            profile_input_emit(input, (dfu_controller_action)action, 0);
    }
    input->physical_mask = 0u;
    input->pending_mask = 0u;
    input->pending_deadline_ns = 0u;
    memset(input->active_masks, 0, sizeof(input->active_masks));
    input->active_actions = 0u;
}

static int is_game_action(dfu_controller_action action)
{
    return (unsigned)action <= DFU_CONTROLLER_ACTION_TRAVEL_MAP;
}

int dfu_controller_profile_find_conflicts(
    const dfu_controller_profile *profile, dfu_controller_action target,
    const dfu_controller_chord *binding,
    dfu_controller_action *conflicts, size_t conflicts_capacity,
    size_t *conflicts_count)
{
    size_t found = 0;

    if (conflicts_count)
        *conflicts_count = 0;
    if (!profile || (unsigned)target >= DFU_CONTROLLER_ACTION_COUNT ||
        !chord_valid(binding))
        return -1;
    if (binding->count == 0u)
        return 0;
    for (unsigned i = 0; i < DFU_CONTROLLER_ACTION_COUNT; ++i) {
        if (i == (unsigned)target ||
            !dfu_controller_chord_equal(&profile->bindings[i], binding))
            continue;
        if (found < conflicts_capacity && conflicts)
            conflicts[found] = (dfu_controller_action)i;
        ++found;
    }
    if (conflicts_count)
        *conflicts_count = found;
    return found > conflicts_capacity ? 1 : 0;
}

int dfu_controller_profile_set_binding(
    dfu_controller_profile *profile, dfu_controller_action target,
    const dfu_controller_chord *binding,
    dfu_controller_profile_conflict_policy policy)
{
    dfu_controller_chord normalized;
    dfu_controller_action conflicts[DFU_CONTROLLER_ACTION_COUNT];
    size_t conflict_count = 0;
    uint8_t values[DFU_CONTROLLER_PROFILE_MAX_CHORD];

    if (!profile || (unsigned)target >= DFU_CONTROLLER_ACTION_COUNT ||
        !chord_valid(binding) ||
        policy < DFU_CONTROLLER_CONFLICT_CANCEL ||
        policy > DFU_CONTROLLER_CONFLICT_KEEP_DUPLICATE)
        return -1;
    memcpy(values, binding->controls, binding->count);
    if (dfu_controller_chord_make(&normalized, values, binding->count) != 0)
        return -1;
    (void)dfu_controller_profile_find_conflicts(
        profile, target, &normalized, conflicts,
        sizeof(conflicts) / sizeof(conflicts[0]), &conflict_count);
    if (conflict_count && policy == DFU_CONTROLLER_CONFLICT_CANCEL)
        return -2;
    if (conflict_count && policy == DFU_CONTROLLER_CONFLICT_REPLACE) {
        for (size_t i = 0; i < conflict_count; ++i)
            chord_clear(&profile->bindings[conflicts[i]]);
    }
    if (conflict_count && policy == DFU_CONTROLLER_CONFLICT_KEEP_DUPLICATE) {
        if (!is_game_action(target))
            return -3;
        for (size_t i = 0; i < conflict_count; ++i) {
            if (!is_game_action(conflicts[i]))
                return -3;
        }
    }
    profile->bindings[target] = normalized;
    return 0;
}

static int profile_id_valid(const char *id)
{
    static const char prefix[] = "profile-";
    size_t prefix_length = sizeof(prefix) - 1u;

    if (!id || strncmp(id, prefix, prefix_length) != 0 ||
        strlen(id) != prefix_length + 32u)
        return 0;
    for (const char *cursor = id + prefix_length; *cursor; ++cursor) {
        if (!((*cursor >= '0' && *cursor <= '9') ||
              (*cursor >= 'a' && *cursor <= 'f')))
            return 0;
    }
    return 1;
}

static int profile_name_valid(const char *name)
{
    size_t length;

    if (!name)
        return 0;
    length = strlen(name);
    if (length == 0u || length > DFU_CONTROLLER_PROFILE_NAME_MAX ||
        name[0] == ' ' || name[length - 1u] == ' ' ||
        strcasecmp(name, DFU_CONTROLLER_PROFILE_DEFAULT_NAME) == 0)
        return 0;
    for (size_t i = 0; i < length; ++i) {
        unsigned char c = (unsigned char)name[i];
        if (c >= 0x80u ||
            !(isalnum(c) || c == ' ' || c == '_' || c == '-' || c == '.' ||
              c == '(' || c == ')'))
            return 0;
    }
    return 1;
}

static int guid_valid(const char *guid)
{
    if (!guid || !*guid)
        return 1;
    if (strlen(guid) != DFU_CONTROLLER_PROFILE_GUID_MAX)
        return 0;
    for (const char *cursor = guid; *cursor; ++cursor) {
        if (!isxdigit((unsigned char)*cursor))
            return 0;
    }
    return 1;
}

static int path_join(char *output, size_t output_size, const char *directory,
                     const char *leaf)
{
    int result;

    if (!output || output_size == 0u || !directory || !*directory || !leaf ||
        strchr(leaf, '/') || strstr(leaf, ".."))
        return -1;
    result = snprintf(output, output_size, "%s/%s", directory, leaf);
    return result < 0 || (size_t)result >= output_size ? -1 : 0;
}

static int ensure_directory(const char *directory)
{
    struct stat status;
    int fd;

    if (!directory || !*directory)
        return -1;
    if (lstat(directory, &status) != 0) {
        if (errno != ENOENT || mkdir(directory, DFU_PROFILE_DIRECTORY_MODE) != 0)
            return -1;
        if (lstat(directory, &status) != 0)
            return -1;
    }
    if (!S_ISDIR(status.st_mode) || S_ISLNK(status.st_mode))
        return -1;
    fd = open(directory, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0)
        return -1;
    close(fd);
    return 0;
}

static int existing_directory_is_safe(const char *directory)
{
    struct stat status;
    int fd;

    if (!directory || !*directory || lstat(directory, &status) != 0 ||
        !S_ISDIR(status.st_mode) || S_ISLNK(status.st_mode))
        return 0;
    fd = open(directory, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0)
        return 0;
    close(fd);
    return 1;
}

static int read_file(const char *path, char **contents, size_t *length)
{
    struct stat status;
    char *buffer;
    size_t used = 0;
    int fd;

    if (!path || !contents || !length)
        return -1;
    fd = open(path, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0)
        return -1;
    if (fstat(fd, &status) != 0 || !S_ISREG(status.st_mode) ||
        status.st_size <= 0 || (uint64_t)status.st_size > DFU_PROFILE_FILE_LIMIT) {
        close(fd);
        return -1;
    }
    buffer = (char *)malloc((size_t)status.st_size + 1u);
    if (!buffer) {
        close(fd);
        return -1;
    }
    while (used < (size_t)status.st_size) {
        ssize_t amount = read(fd, buffer + used,
                              (size_t)status.st_size - used);
        if (amount < 0 && errno == EINTR)
            continue;
        if (amount <= 0) {
            free(buffer);
            close(fd);
            return -1;
        }
        used += (size_t)amount;
    }
    close(fd);
    if (memchr(buffer, '\0', used) != NULL) {
        free(buffer);
        return -1;
    }
    buffer[used] = '\0';
    *contents = buffer;
    *length = used;
    return 0;
}

static int write_all(int fd, const char *buffer, size_t length)
{
    size_t used = 0;

    while (used < length) {
        ssize_t amount = write(fd, buffer + used, length - used);
        if (amount < 0 && errno == EINTR)
            continue;
        if (amount <= 0)
            return -1;
        used += (size_t)amount;
    }
    return 0;
}

static int atomic_write(const char *directory, const char *leaf,
                        const char *contents, size_t length, int allow_replace)
{
    char target[PATH_MAX];
    char temporary[PATH_MAX];
    struct stat existing;
    int fd = -1;
    int directory_fd = -1;
    int result = -1;

    if (!contents || length > DFU_PROFILE_FILE_LIMIT ||
        ensure_directory(directory) != 0 ||
        path_join(target, sizeof(target), directory, leaf) != 0)
        return -1;
    if (lstat(target, &existing) == 0) {
        if (!allow_replace || !S_ISREG(existing.st_mode) ||
            S_ISLNK(existing.st_mode))
            return -1;
    } else if (errno != ENOENT) {
        return -1;
    }
    for (unsigned attempt = 0; attempt < DFU_PROFILE_TEMP_MAX; ++attempt) {
        unsigned long long counter = __atomic_add_fetch(
            &unique_counter, 1u, __ATOMIC_RELAXED);
        int amount = snprintf(temporary, sizeof(temporary),
                              "%s/.tmp-%ld-%llu", directory,
                              (long)getpid(), counter);
        if (amount < 0 || (size_t)amount >= sizeof(temporary))
            return -1;
        fd = open(temporary, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW |
                                O_CLOEXEC,
                  DFU_PROFILE_FILE_MODE);
        if (fd >= 0 || errno != EEXIST)
            break;
    }
    if (fd < 0)
        return -1;
    if (fchmod(fd, DFU_PROFILE_FILE_MODE) != 0 ||
        write_all(fd, contents, length) != 0 || fsync(fd) != 0)
        goto cleanup;
    if (close(fd) != 0) {
        fd = -1;
        goto cleanup;
    }
    fd = -1;
    if (rename(temporary, target) != 0)
        goto cleanup;
    directory_fd = open(directory, O_RDONLY | O_DIRECTORY | O_NOFOLLOW |
                                      O_CLOEXEC);
    if (directory_fd < 0 || fsync(directory_fd) != 0)
        goto cleanup_after_rename;
    result = 0;

cleanup_after_rename:
    if (directory_fd >= 0)
        close(directory_fd);
    if (result == 0)
        return 0;
    return -1;

cleanup:
    if (fd >= 0)
        close(fd);
    (void)unlink(temporary);
    return result;
}

static int id_is_listed(const char *directory, const char *ignored_id,
                        const char *name)
{
    DIR *stream;
    struct dirent *entry;
    char path[PATH_MAX];

    if (strcasecmp(name, DFU_CONTROLLER_PROFILE_DEFAULT_NAME) == 0)
        return 1;
    stream = opendir(directory);
    if (!stream)
        return 0;
    while ((entry = readdir(stream)) != NULL) {
        size_t length = strlen(entry->d_name);
        char id[DFU_CONTROLLER_PROFILE_ID_MAX + 1u];
        char leaf[DFU_CONTROLLER_PROFILE_ID_MAX +
                  sizeof(DFU_PROFILE_FILE_SUFFIX)];
        dfu_controller_profile profile;
        struct stat status;

        if (length <= sizeof(DFU_PROFILE_FILE_SUFFIX) - 1u ||
            strcmp(entry->d_name + length -
                       (sizeof(DFU_PROFILE_FILE_SUFFIX) - 1u),
                   DFU_PROFILE_FILE_SUFFIX) != 0)
            continue;
        memcpy(id, entry->d_name,
               length - (sizeof(DFU_PROFILE_FILE_SUFFIX) - 1u));
        id[length - (sizeof(DFU_PROFILE_FILE_SUFFIX) - 1u)] = '\0';
        if (!profile_id_valid(id) ||
            (ignored_id && strcmp(id, ignored_id) == 0) ||
            append_suffix(id, leaf, sizeof(leaf)) != 0 ||
            path_join(path, sizeof(path), directory, leaf) != 0)
            continue;
        if (lstat(path, &status) != 0 || !S_ISREG(status.st_mode) ||
            S_ISLNK(status.st_mode) ||
            parse_profile_file(path, id, &profile, NULL) != 0)
            continue;
        if (strcasecmp(profile.name, name) == 0) {
            closedir(stream);
            return 1;
        }
    }
    closedir(stream);
    return 0;
}

static void generate_profile_id(char *output, size_t output_size)
{
    unsigned char random_bytes[16];
    int random_fd = open("/dev/urandom", O_RDONLY | O_CLOEXEC);
    size_t used = 0;

    if (random_fd >= 0) {
        while (used < sizeof(random_bytes)) {
            ssize_t amount = read(random_fd, random_bytes + used,
                                  sizeof(random_bytes) - used);
            if (amount < 0 && errno == EINTR)
                continue;
            if (amount <= 0)
                break;
            used += (size_t)amount;
        }
        close(random_fd);
    }
    if (used != sizeof(random_bytes)) {
        struct timespec now;
        uint64_t a;
        uint64_t b;
        (void)clock_gettime(CLOCK_REALTIME, &now);
        a = ((uint64_t)(unsigned long)now.tv_sec << 32) ^
            (uint64_t)(unsigned long)now.tv_nsec;
        b = ((uint64_t)(unsigned long)getpid() << 32) ^
            __atomic_add_fetch(&unique_counter, 1u, __ATOMIC_RELAXED);
        memcpy(random_bytes, &a, sizeof(a));
        memcpy(random_bytes + sizeof(a), &b, sizeof(b));
    }
    (void)snprintf(output, output_size,
                   "profile-%02x%02x%02x%02x%02x%02x%02x%02x"
                   "%02x%02x%02x%02x%02x%02x%02x%02x",
                   random_bytes[0], random_bytes[1], random_bytes[2],
                   random_bytes[3], random_bytes[4], random_bytes[5],
                   random_bytes[6], random_bytes[7], random_bytes[8],
                   random_bytes[9], random_bytes[10], random_bytes[11],
                   random_bytes[12], random_bytes[13], random_bytes[14],
                   random_bytes[15]);
}

static int serialize_profile(const dfu_controller_profile *profile,
                             char *output, size_t output_size,
                             size_t *output_length)
{
    size_t used = 0;
    int amount;

    if (!profile || !output || !output_length || !profile_id_valid(profile->id) ||
        !profile_name_valid(profile->name) || !guid_valid(profile->device_guid))
        return -1;
    amount = snprintf(output, output_size,
                      "schema=%u\nid=%s\nname=%s\ndevice_guid=%s\n",
                      DFU_CONTROLLER_PROFILE_SCHEMA, profile->id,
                      profile->name, profile->device_guid);
    if (amount < 0 || (size_t)amount >= output_size)
        return -1;
    used = (size_t)amount;
    for (unsigned action = 0; action < DFU_CONTROLLER_ACTION_COUNT; ++action) {
        char binding[DFU_CONTROLLER_CONTROL_COUNT * 8u];
        if (dfu_controller_chord_format(&profile->bindings[action], binding,
                                        sizeof(binding)) != 0)
            return -1;
        amount = snprintf(output + used, output_size - used, "binding.%s=%s\n",
                          action_ids[action], binding);
        if (amount < 0 || (size_t)amount >= output_size - used)
            return -1;
        used += (size_t)amount;
    }
    *output_length = used;
    return 0;
}

static int parse_profile_file(const char *path, const char *expected_id,
                              dfu_controller_profile *profile,
                              int *unsupported_version)
{
    static const char schema_key[] = "schema";
    static const char id_key[] = "id";
    static const char name_key[] = "name";
    static const char guid_key[] = "device_guid";
    char *contents = NULL;
    size_t length = 0;
    char *line;
    int schema_seen = 0;
    int id_seen = 0;
    int name_seen = 0;
    int guid_seen = 0;
    uint32_t binding_seen = 0;
    dfu_controller_profile parsed;
    int result = -1;

    if (unsupported_version)
        *unsupported_version = 0;
    if (read_file(path, &contents, &length) != 0)
        return -1;
    memset(&parsed, 0, sizeof(parsed));
    line = contents;
    while (line && *line) {
        char *next = strchr(line, '\n');
        char *separator;
        char *key;
        char *value;
        size_t line_length;

        if (next)
            *next++ = '\0';
        line_length = strlen(line);
        if (line_length && line[line_length - 1u] == '\r')
            line[--line_length] = '\0';
        if (line_length > 512u)
            goto done;
        key = line;
        while (*key == ' ' || *key == '\t')
            ++key;
        if (!*key || *key == '#') {
            line = next;
            continue;
        }
        separator = strchr(key, '=');
        if (!separator)
            goto done;
        *separator++ = '\0';
        value = separator;
        while (*value == ' ' || *value == '\t')
            ++value;
        char *key_end = key + strlen(key);
        while (key_end > key && (key_end[-1] == ' ' || key_end[-1] == '\t'))
            *--key_end = '\0';
        char *value_end = value + strlen(value);
        while (value_end > value &&
               (value_end[-1] == ' ' || value_end[-1] == '\t'))
            *--value_end = '\0';
        if (strcmp(key, schema_key) == 0) {
            char *end = NULL;
            unsigned long version;
            if (schema_seen++)
                goto done;
            errno = 0;
            version = strtoul(value, &end, 10);
            if (errno || !end || *end || version != DFU_CONTROLLER_PROFILE_SCHEMA) {
                if (unsupported_version)
                    *unsupported_version = 1;
                goto done;
            }
        } else if (strcmp(key, id_key) == 0) {
            if (id_seen++ || strlen(value) > DFU_CONTROLLER_PROFILE_ID_MAX)
                goto done;
            (void)snprintf(parsed.id, sizeof(parsed.id), "%s", value);
        } else if (strcmp(key, name_key) == 0) {
            if (name_seen++ || strlen(value) > DFU_CONTROLLER_PROFILE_NAME_MAX)
                goto done;
            (void)snprintf(parsed.name, sizeof(parsed.name), "%s", value);
        } else if (strcmp(key, guid_key) == 0) {
            if (guid_seen++ || strlen(value) > DFU_CONTROLLER_PROFILE_GUID_MAX)
                goto done;
            (void)snprintf(parsed.device_guid, sizeof(parsed.device_guid),
                           "%s", value);
        } else if (strncmp(key, "binding.", 8u) == 0) {
            dfu_controller_action action;
            if (dfu_controller_action_parse(key + 8u, &action) != 0 ||
                (binding_seen & (UINT32_C(1) << (unsigned)action)) != 0u ||
                dfu_controller_chord_parse(value,
                                           &parsed.bindings[action]) != 0)
                goto done;
            binding_seen |= UINT32_C(1) << (unsigned)action;
        } else {
            goto done;
        }
        line = next;
    }
    if (!schema_seen || !id_seen || !name_seen || !guid_seen ||
        /* Profiles written before the in-game manager existed carry every
         * other binding but not this one; the loader fills it with the
         * default chord, so it is not required for a valid file. */
        (binding_seen &
         (((UINT32_C(1) << DFU_CONTROLLER_ACTION_COUNT) - 1u) &
          ~(UINT32_C(1) << DFU_CONTROLLER_ACTION_OPTIMIZATION_MANAGER))) !=
            (((UINT32_C(1) << DFU_CONTROLLER_ACTION_COUNT) - 1u) &
             ~(UINT32_C(1) << DFU_CONTROLLER_ACTION_OPTIMIZATION_MANAGER)) ||
        !profile_id_valid(parsed.id) ||
        (expected_id && strcmp(parsed.id, expected_id) != 0) ||
        !profile_name_valid(parsed.name) || !guid_valid(parsed.device_guid))
        goto done;
    if (profile)
        *profile = parsed;
    result = 0;

done:
    free(contents);
    (void)length;
    return result;
}

static int profile_path(char *output, size_t output_size,
                        const char *directory, const char *profile_id)
{
    char leaf[DFU_CONTROLLER_PROFILE_ID_MAX + sizeof(DFU_PROFILE_FILE_SUFFIX)];

    if (!profile_id_valid(profile_id))
        return -1;
    if (snprintf(leaf, sizeof(leaf), "%s%s", profile_id,
                 DFU_PROFILE_FILE_SUFFIX) >= (int)sizeof(leaf))
        return -1;
    return path_join(output, output_size, directory, leaf);
}

static int read_selection(const char *directory, char *profile_id,
                          size_t profile_id_size)
{
    char path[PATH_MAX];
    char *contents = NULL;
    size_t length = 0;
    char *cursor;
    int schema_seen = 0;
    int profile_seen = 0;
    int result = -1;

    if (!existing_directory_is_safe(directory) ||
        path_join(path, sizeof(path), directory, "selected") != 0 ||
        read_file(path, &contents, &length) != 0)
        return -1;
    cursor = contents;
    while (cursor && *cursor) {
        char *next = strchr(cursor, '\n');
        char *separator;
        if (next)
            *next++ = '\0';
        if ((separator = strchr(cursor, '=')) == NULL)
            goto done;
        *separator++ = '\0';
        if (strcmp(cursor, "schema") == 0) {
            if (schema_seen++ || strcmp(separator, "1") != 0)
                goto done;
        } else if (strcmp(cursor, "profile") == 0) {
            size_t size = strlen(separator) + 1u;
            if (profile_seen++ || size > profile_id_size ||
                (strcmp(separator, DFU_CONTROLLER_PROFILE_DEFAULT_ID) != 0 &&
                 !profile_id_valid(separator)))
                goto done;
            memcpy(profile_id, separator, size);
        } else if (*cursor) {
            goto done;
        }
        cursor = next;
    }
    if (schema_seen && profile_seen)
        result = 0;

done:
    free(contents);
    (void)length;
    return result;
}

static int write_selection(const char *directory, const char *profile_id)
{
    char contents[DFU_CONTROLLER_PROFILE_ID_MAX + 64u];
    int amount;

    if (!directory || !profile_id ||
        (strcmp(profile_id, DFU_CONTROLLER_PROFILE_DEFAULT_ID) != 0 &&
         !profile_id_valid(profile_id)))
        return -1;
    amount = snprintf(contents, sizeof(contents), "schema=1\nprofile=%s\n",
                      profile_id);
    if (amount < 0 || (size_t)amount >= sizeof(contents))
        return -1;
    return atomic_write(directory, "selected", contents, (size_t)amount, 1);
}

dfu_controller_profile_load_status dfu_controller_profile_load(
    const char *directory, const char *profile_id,
    dfu_controller_profile *profile)
{
    char path[PATH_MAX];
    int unsupported = 0;

    if (!profile)
        return DFU_CONTROLLER_PROFILE_INVALID_ARGUMENT;
    if (!profile_id || strcmp(profile_id, DFU_CONTROLLER_PROFILE_DEFAULT_ID) == 0) {
        dfu_controller_profile_default(profile);
        return profile_id ? DFU_CONTROLLER_PROFILE_LOADED
                          : DFU_CONTROLLER_PROFILE_DEFAULT_FALLBACK;
    }
    if (!directory || !existing_directory_is_safe(directory) ||
        !profile_id_valid(profile_id) ||
        profile_path(path, sizeof(path), directory, profile_id) != 0 ||
        parse_profile_file(path, profile_id, profile, &unsupported) != 0) {
        dfu_controller_profile_default(profile);
        return DFU_CONTROLLER_PROFILE_DEFAULT_FALLBACK;
    }
    /* Profiles written before the in-game manager existed have no entry for
     * it.  Give them the default chord instead of leaving the action
     * unreachable; an explicitly bound chord is preserved as-is. */
    if (profile->bindings[DFU_CONTROLLER_ACTION_OPTIMIZATION_MANAGER].count ==
        0u) {
        chord_set_two(
            &profile->bindings[DFU_CONTROLLER_ACTION_OPTIMIZATION_MANAGER],
            DFU_CONTROLLER_CONTROL_FN, DFU_CONTROLLER_CONTROL_SELECT);
    }
    return DFU_CONTROLLER_PROFILE_LOADED;
}

dfu_controller_profile_load_status dfu_controller_profile_load_selected(
    const char *directory, dfu_controller_profile *profile)
{
    char selected[DFU_CONTROLLER_PROFILE_ID_MAX + 1u];

    if (!profile)
        return DFU_CONTROLLER_PROFILE_INVALID_ARGUMENT;
    if (!directory || read_selection(directory, selected, sizeof(selected)) != 0)
        return dfu_controller_profile_load(NULL, NULL, profile);
    return dfu_controller_profile_load(directory, selected, profile);
}

int dfu_controller_profile_save(const char *directory,
                                const dfu_controller_profile *profile)
{
    char path[PATH_MAX];
    char contents[DFU_PROFILE_FILE_LIMIT];
    struct stat status;
    size_t length = 0;
    int replace;

    if (!directory || !profile || !profile_id_valid(profile->id) ||
        profile_path(path, sizeof(path), directory, profile->id) != 0 ||
        serialize_profile(profile, contents, sizeof(contents), &length) != 0)
        return -1;
    if (lstat(path, &status) == 0) {
        if (!S_ISREG(status.st_mode) || S_ISLNK(status.st_mode))
            return -1;
        replace = 1;
    } else if (errno == ENOENT) {
        replace = 0;
    } else {
        return -1;
    }
    return atomic_write(directory, strrchr(path, '/') + 1, contents, length,
                        replace);
}

static int append_suffix(const char *id, char *output, size_t output_size)
{
    int amount = snprintf(output, output_size, "%s%s", id,
                          DFU_PROFILE_FILE_SUFFIX);
    return amount < 0 || (size_t)amount >= output_size ? -1 : 0;
}

static int emit_entry(dfu_controller_profile_list_fn callback, void *opaque,
                      const char *id, const char *name, int built_in,
                      int readable)
{
    dfu_controller_profile_entry entry;

    if (!callback)
        return 0;
    memset(&entry, 0, sizeof(entry));
    (void)snprintf(entry.id, sizeof(entry.id), "%s", id);
    (void)snprintf(entry.name, sizeof(entry.name), "%s", name);
    entry.built_in = built_in;
    entry.readable = readable;
    return callback(opaque, &entry);
}

int dfu_controller_profile_list(const char *directory,
                                dfu_controller_profile_list_fn callback,
                                void *opaque)
{
    DIR *stream;
    struct dirent *entry;
    int result;

    if (!directory || !callback || ensure_directory(directory) != 0)
        return -1;
    result = emit_entry(callback, opaque, DFU_CONTROLLER_PROFILE_DEFAULT_ID,
                        DFU_CONTROLLER_PROFILE_DEFAULT_NAME, 1, 1);
    if (result != 0)
        return result;
    stream = opendir(directory);
    if (!stream)
        return -1;
    while ((entry = readdir(stream)) != NULL) {
        size_t length = strlen(entry->d_name);
        size_t suffix_length = sizeof(DFU_PROFILE_FILE_SUFFIX) - 1u;
        char id[DFU_CONTROLLER_PROFILE_ID_MAX + 1u];
        char path[PATH_MAX];
        struct stat status;
        dfu_controller_profile profile;
        int readable;
        int callback_result;

        if (length <= suffix_length ||
            strcmp(entry->d_name + length - suffix_length,
                   DFU_PROFILE_FILE_SUFFIX) != 0 ||
            length - suffix_length > DFU_CONTROLLER_PROFILE_ID_MAX)
            continue;
        memcpy(id, entry->d_name, length - suffix_length);
        id[length - suffix_length] = '\0';
        if (!profile_id_valid(id) ||
            path_join(path, sizeof(path), directory, entry->d_name) != 0 ||
            lstat(path, &status) != 0 || !S_ISREG(status.st_mode) ||
            S_ISLNK(status.st_mode))
            continue;
        readable = parse_profile_file(path, id, &profile, NULL) == 0;
        callback_result = emit_entry(
            callback, opaque, id,
            readable ? profile.name : "Unavailable profile", 0, readable);
        if (callback_result != 0) {
            closedir(stream);
            return callback_result;
        }
    }
    closedir(stream);
    return 0;
}

static int unique_profile_id(const char *directory,
                             char *profile_id, size_t size)
{
    char leaf[DFU_CONTROLLER_PROFILE_ID_MAX + sizeof(DFU_PROFILE_FILE_SUFFIX)];
    char path[PATH_MAX];
    struct stat status;

    for (unsigned attempt = 0; attempt < DFU_PROFILE_TEMP_MAX; ++attempt) {
        generate_profile_id(profile_id, size);
        if (!profile_id_valid(profile_id) ||
            append_suffix(profile_id, leaf, sizeof(leaf)) != 0 ||
            path_join(path, sizeof(path), directory, leaf) != 0)
            return -1;
        if (lstat(path, &status) != 0 && errno == ENOENT)
            return 0;
    }
    return -1;
}

int dfu_controller_profile_create(const char *directory, const char *name,
                                  const char *copy_profile_id,
                                  char *created_id, size_t created_id_size)
{
    dfu_controller_profile profile;
    char id[DFU_CONTROLLER_PROFILE_ID_MAX + 1u];

    if (!directory || !profile_name_valid(name) || !created_id ||
        created_id_size == 0u || ensure_directory(directory) != 0 ||
        id_is_listed(directory, NULL, name))
        return -1;
    if (copy_profile_id) {
        if (dfu_controller_profile_load(directory, copy_profile_id, &profile) !=
            DFU_CONTROLLER_PROFILE_LOADED)
            return -1;
    } else {
        (void)dfu_controller_profile_load_selected(directory, &profile);
    }
    if (unique_profile_id(directory, id, sizeof(id)) != 0 ||
        strlen(id) + 1u > created_id_size)
        return -1;
    (void)snprintf(profile.id, sizeof(profile.id), "%s", id);
    (void)snprintf(profile.name, sizeof(profile.name), "%s", name);
    if (dfu_controller_profile_save(directory, &profile) != 0)
        return -1;
    if (write_selection(directory, id) != 0) {
        /* A profile creation is not successful until selection commits too.
         * Remove the new file on failure so it cannot appear as a profile the
         * user did not create or leave the active selection half changed. */
        (void)dfu_controller_profile_delete(directory, id);
        return -1;
    }
    memcpy(created_id, id, strlen(id) + 1u);
    return 0;
}

int dfu_controller_profile_duplicate(const char *directory,
                                     const char *source_profile_id,
                                     const char *name,
                                     char *created_id,
                                     size_t created_id_size)
{
    if (!source_profile_id)
        return -1;
    return dfu_controller_profile_create(directory, name, source_profile_id,
                                         created_id, created_id_size);
}

int dfu_controller_profile_rename(const char *directory,
                                  const char *profile_id, const char *name)
{
    dfu_controller_profile profile;

    if (!directory || !profile_id_valid(profile_id) ||
        !profile_name_valid(name) || id_is_listed(directory, profile_id, name) ||
        dfu_controller_profile_load(directory, profile_id, &profile) !=
            DFU_CONTROLLER_PROFILE_LOADED)
        return -1;
    (void)snprintf(profile.name, sizeof(profile.name), "%s", name);
    return dfu_controller_profile_save(directory, &profile);
}

int dfu_controller_profile_delete(const char *directory,
                                  const char *profile_id)
{
    char path[PATH_MAX];
    char selected[DFU_CONTROLLER_PROFILE_ID_MAX + 1u];
    struct stat status;
    int selection_valid;

    if (!directory || !profile_id_valid(profile_id) ||
        ensure_directory(directory) != 0 ||
        profile_path(path, sizeof(path), directory, profile_id) != 0 ||
        lstat(path, &status) != 0 || !S_ISREG(status.st_mode) ||
        S_ISLNK(status.st_mode))
        return -1;
    selection_valid = read_selection(directory, selected, sizeof(selected)) == 0;
    if (selection_valid && strcmp(selected, profile_id) == 0 &&
        write_selection(directory, DFU_CONTROLLER_PROFILE_DEFAULT_ID) != 0)
        return -1;
    if (unlink(path) != 0)
        return -1;
    int directory_fd = open(directory, O_RDONLY | O_DIRECTORY | O_NOFOLLOW |
                                      O_CLOEXEC);
    if (directory_fd >= 0) {
        int result = fsync(directory_fd);
        close(directory_fd);
        if (result != 0)
            return -1;
    }
    return 0;
}

int dfu_controller_profile_reset(const char *directory,
                                 const char *profile_id)
{
    dfu_controller_profile existing;
    dfu_controller_profile defaults;

    if (!directory || !profile_id_valid(profile_id) ||
        dfu_controller_profile_load(directory, profile_id, &existing) !=
            DFU_CONTROLLER_PROFILE_LOADED)
        return -1;
    dfu_controller_profile_default(&defaults);
    (void)snprintf(defaults.id, sizeof(defaults.id), "%s", existing.id);
    (void)snprintf(defaults.name, sizeof(defaults.name), "%s", existing.name);
    (void)snprintf(defaults.device_guid, sizeof(defaults.device_guid), "%s",
                   existing.device_guid);
    return dfu_controller_profile_save(directory, &defaults);
}

int dfu_controller_profile_select(const char *directory,
                                   const char *profile_id)
{
    dfu_controller_profile profile;

    if (!directory || !profile_id ||
        dfu_controller_profile_load(directory, profile_id, &profile) !=
            DFU_CONTROLLER_PROFILE_LOADED)
        return -1;
    return write_selection(directory, profile_id);
}

void dfu_controller_profile_capture_begin(
    dfu_controller_profile_capture *capture,
    dfu_controller_control activation_control, uint64_t initially_held_mask)
{
    dfu_controller_profile_capture_begin_ex(
        capture, activation_control, initially_held_mask,
        UINT64_C(1) << DFU_CONTROLLER_CONTROL_B);
}

void dfu_controller_profile_capture_begin_ex(
    dfu_controller_profile_capture *capture,
    dfu_controller_control activation_control, uint64_t initially_held_mask,
    uint64_t cancel_mask)
{
    if (!capture)
        return;
    memset(capture, 0, sizeof(*capture));
    if ((unsigned)activation_control >= DFU_CONTROLLER_CONTROL_COUNT) {
        capture->state = DFU_CONTROLLER_CAPTURE_INVALID;
        return;
    }
    capture->activation_control = (uint8_t)activation_control;
    capture->current_mask = initially_held_mask;
    capture->blocked_mask = initially_held_mask;
    capture->cancel_mask = cancel_mask;
    if (initially_held_mask & (UINT64_C(1) << activation_control))
        capture->state = DFU_CONTROLLER_CAPTURE_WAIT_ACTIVATION_RELEASE;
    else if (initially_held_mask)
        capture->state = DFU_CONTROLLER_CAPTURE_WAIT_NEUTRAL;
    else
        capture->state = DFU_CONTROLLER_CAPTURE_WAIT_PRESS;
}

void dfu_controller_profile_capture_button(
    dfu_controller_profile_capture *capture,
    dfu_controller_control control, int down, uint64_t now_ns)
{
    uint64_t mask;
    int was_down;

    if (!capture || (unsigned)control >= DFU_CONTROLLER_CONTROL_COUNT ||
        capture->state == DFU_CONTROLLER_CAPTURE_INVALID ||
        capture->state == DFU_CONTROLLER_CAPTURE_COMPLETE ||
        capture->state == DFU_CONTROLLER_CAPTURE_CANCELLED)
        return;
    dfu_controller_profile_capture_tick(capture, now_ns);
    mask = UINT64_C(1) << control;
    was_down = (capture->current_mask & mask) != 0u;
    if (down)
        capture->current_mask |= mask;
    else
        capture->current_mask &= ~mask;

    if (capture->state == DFU_CONTROLLER_CAPTURE_WAIT_ACTIVATION_RELEASE) {
        if (control == capture->activation_control && !down) {
            capture->blocked_mask &= ~mask;
            capture->state = capture->current_mask
                                 ? DFU_CONTROLLER_CAPTURE_WAIT_NEUTRAL
                                 : DFU_CONTROLLER_CAPTURE_WAIT_PRESS;
        }
        return;
    }
    if (capture->state == DFU_CONTROLLER_CAPTURE_WAIT_NEUTRAL) {
        capture->blocked_mask &= ~mask;
        if (capture->current_mask == 0u && capture->blocked_mask == 0u)
            capture->state = DFU_CONTROLLER_CAPTURE_WAIT_PRESS;
        return;
    }
    if (capture->state == DFU_CONTROLLER_CAPTURE_WAIT_PRESS) {
        if (!down || was_down)
            return;
        if (capture->cancel_mask & mask) {
            capture->state = DFU_CONTROLLER_CAPTURE_CANCELLED;
            return;
        }
        capture->captured_mask = mask;
        capture->deadline_ns = 0u;
        capture->state = DFU_CONTROLLER_CAPTURE_WAIT_RELEASE;
        return;
    }
    if (capture->state == DFU_CONTROLLER_CAPTURE_WAIT_RELEASE) {
        if (down && !was_down) {
            if (capture->cancel_mask & mask) {
                capture->state = DFU_CONTROLLER_CAPTURE_CANCELLED;
                return;
            }
            capture->captured_mask |= mask;
            capture->deadline_ns = 0u;
        }
        if (!down && (capture->current_mask & capture->captured_mask) == 0u) {
            capture->state = DFU_CONTROLLER_CAPTURE_CHORD_WINDOW;
            capture->deadline_ns = now_ns +
                                   DFU_CONTROLLER_PROFILE_CAPTURE_GRACE_NS;
        }
        return;
    }
    if (capture->state == DFU_CONTROLLER_CAPTURE_CHORD_WINDOW && down &&
        !was_down) {
        if (capture->cancel_mask & mask) {
            capture->state = DFU_CONTROLLER_CAPTURE_CANCELLED;
            return;
        }
        capture->captured_mask |= mask;
        capture->deadline_ns = 0u;
        capture->state = DFU_CONTROLLER_CAPTURE_WAIT_RELEASE;
    }
}

void dfu_controller_profile_capture_tick(
    dfu_controller_profile_capture *capture, uint64_t now_ns)
{
    if (!capture || capture->state != DFU_CONTROLLER_CAPTURE_CHORD_WINDOW ||
        now_ns < capture->deadline_ns)
        return;
    capture->state = (capture->current_mask & capture->captured_mask) == 0u
                         ? DFU_CONTROLLER_CAPTURE_COMPLETE
                         : DFU_CONTROLLER_CAPTURE_WAIT_RELEASE;
}

int dfu_controller_profile_capture_result(
    const dfu_controller_profile_capture *capture,
    dfu_controller_chord *chord)
{
    uint8_t controls[DFU_CONTROLLER_PROFILE_MAX_CHORD];
    size_t count = 0;

    if (!capture || !chord ||
        capture->state != DFU_CONTROLLER_CAPTURE_COMPLETE)
        return -1;
    for (unsigned control = 0; control < DFU_CONTROLLER_CONTROL_COUNT;
         ++control) {
        if ((capture->captured_mask & (UINT64_C(1) << control)) != 0u)
            controls[count++] = (uint8_t)control;
    }
    return dfu_controller_chord_make(chord, controls, count);
}

static int profile_sync_request_id_valid(const char *request_id)
{
    if (!request_id || strlen(request_id) !=
                           DFU_CONTROLLER_PROFILE_SYNC_REQUEST_ID_MAX)
        return 0;
    for (const char *cursor = request_id; *cursor; ++cursor) {
        if (!((*cursor >= '0' && *cursor <= '9') ||
              (*cursor >= 'a' && *cursor <= 'f')))
            return 0;
    }
    return 1;
}

static int profile_sync_read_request(const char *directory, const char *leaf,
                                     char *request_id,
                                     size_t request_id_size)
{
    char path[PATH_MAX];
    char *contents = NULL;
    size_t length = 0;
    int schema_seen = 0;
    int request_seen = 0;
    int result = -1;

    if (!directory || !leaf || !request_id ||
        request_id_size <= DFU_CONTROLLER_PROFILE_SYNC_REQUEST_ID_MAX ||
        path_join(path, sizeof(path), directory, leaf) != 0 ||
        read_file(path, &contents, &length) != 0)
        return -1;
    char *cursor = contents;
    while (cursor && *cursor) {
        char *next = strchr(cursor, '\n');
        char *separator;
        if (next)
            *next++ = '\0';
        size_t line_length = strlen(cursor);
        if (line_length && cursor[line_length - 1u] == '\r')
            cursor[--line_length] = '\0';
        if (!line_length) {
            cursor = next;
            continue;
        }
        separator = strchr(cursor, '=');
        if (!separator)
            goto done;
        *separator++ = '\0';
        if (strcmp(cursor, "schema") == 0) {
            if (schema_seen++ || strcmp(separator, "1") != 0)
                goto done;
        } else if (strcmp(cursor, "request") == 0) {
            if (request_seen++ ||
                strlen(separator) !=
                    DFU_CONTROLLER_PROFILE_SYNC_REQUEST_ID_MAX ||
                !profile_sync_request_id_valid(separator))
                goto done;
            memcpy(request_id, separator,
                   DFU_CONTROLLER_PROFILE_SYNC_REQUEST_ID_MAX + 1u);
        } else {
            goto done;
        }
        cursor = next;
    }
    if (schema_seen && request_seen)
        result = 0;

done:
    free(contents);
    (void)length;
    return result;
}

static const char *profile_sync_capture_state_name(int state)
{
    switch ((dfu_controller_profile_capture_state)state) {
    case DFU_CONTROLLER_CAPTURE_WAIT_ACTIVATION_RELEASE:
        return "WAIT_ACTIVATION_RELEASE";
    case DFU_CONTROLLER_CAPTURE_WAIT_NEUTRAL:
        return "WAIT_NEUTRAL";
    case DFU_CONTROLLER_CAPTURE_WAIT_PRESS:
        return "WAIT_PRESS";
    case DFU_CONTROLLER_CAPTURE_CHORD_WINDOW:
        return "CHORD_WINDOW";
    case DFU_CONTROLLER_CAPTURE_WAIT_RELEASE:
        return "WAIT_RELEASE";
    case DFU_CONTROLLER_CAPTURE_COMPLETE:
        return "COMPLETE";
    case DFU_CONTROLLER_CAPTURE_CANCELLED:
        return "CANCELLED";
    case DFU_CONTROLLER_CAPTURE_INVALID:
    default:
        return "INVALID";
    }
}

static void profile_sync_write_capture_state(
    dfu_controller_profile_sync *sync)
{
    char contents[192];
    int amount;
    int state;

    if (!sync || !sync->capture_active)
        return;
    state = (int)sync->capture.state;
    if (sync->capture_status_written && sync->capture_last_state == state)
        return;
    amount = snprintf(contents, sizeof(contents),
                      "schema=1\nrequest=%s\nstate=%s\n",
                      sync->capture_request_id,
                      profile_sync_capture_state_name(state));
    if (amount > 0 && (size_t)amount < sizeof(contents))
        (void)atomic_write(sync->directory,
                           DFU_CONTROLLER_PROFILE_CAPTURE_STATUS_FILE,
                           contents, (size_t)amount, 1);
    sync->capture_last_state = state;
    sync->capture_status_written = 1;

    if (sync->capture.state == DFU_CONTROLLER_CAPTURE_COMPLETE ||
        sync->capture.state == DFU_CONTROLLER_CAPTURE_CANCELLED ||
        sync->capture.state == DFU_CONTROLLER_CAPTURE_INVALID) {
        dfu_controller_chord chord;
        char chord_text[DFU_CONTROLLER_CONTROL_COUNT * 8u];
        const char *result_state =
            sync->capture.state == DFU_CONTROLLER_CAPTURE_COMPLETE
                ? "COMPLETE"
                : (sync->capture.state == DFU_CONTROLLER_CAPTURE_CANCELLED
                       ? "CANCELLED"
                       : "INVALID");
        if (sync->capture.state == DFU_CONTROLLER_CAPTURE_COMPLETE &&
            dfu_controller_profile_capture_result(&sync->capture, &chord) ==
                0 &&
            dfu_controller_chord_format(&chord, chord_text,
                                        sizeof(chord_text)) == 0) {
            amount = snprintf(contents, sizeof(contents),
                              "schema=1\nrequest=%s\nstate=%s\nchord=%s\n",
                              sync->capture_request_id, result_state,
                              chord_text);
        } else {
            amount = snprintf(contents, sizeof(contents),
                              "schema=1\nrequest=%s\nstate=%s\n",
                              sync->capture_request_id, result_state);
        }
        if (amount > 0 && (size_t)amount < sizeof(contents))
            (void)atomic_write(sync->directory,
                               DFU_CONTROLLER_PROFILE_CAPTURE_RESULT_FILE,
                               contents, (size_t)amount, 1);
        sync->capture_terminal_pending = 1;
    }
}

int dfu_controller_profile_sync_init(dfu_controller_profile_sync *sync,
                                     const char *directory)
{
    if (!sync)
        return -1;
    memset(sync, 0, sizeof(*sync));
    sync->notify_fd = -1;
    sync->watch_descriptor = -1;
    sync->capture_last_state = -1;
    if (!directory || !*directory || strlen(directory) >= sizeof(sync->directory) ||
        ensure_directory(directory) != 0)
        return -1;
    memcpy(sync->directory, directory, strlen(directory) + 1u);
    sync->notify_fd = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
    if (sync->notify_fd < 0)
        goto fail;
    sync->watch_descriptor = inotify_add_watch(
        sync->notify_fd, sync->directory,
        IN_MOVED_TO | IN_CLOSE_WRITE | IN_CREATE | IN_DELETE_SELF |
            IN_IGNORED);
    if (sync->watch_descriptor < 0)
        goto fail;
    return 0;

fail:
    dfu_controller_profile_sync_deinit(sync);
    return -1;
}

void dfu_controller_profile_sync_deinit(dfu_controller_profile_sync *sync)
{
    if (!sync)
        return;
    if (sync->notify_fd >= 0)
        close(sync->notify_fd);
    memset(sync, 0, sizeof(*sync));
    sync->notify_fd = -1;
    sync->watch_descriptor = -1;
    sync->capture_last_state = -1;
}

unsigned dfu_controller_profile_sync_poll(dfu_controller_profile_sync *sync,
                                          uint64_t now_ns)
{
    union {
        struct inotify_event alignment;
        char bytes[1024];
    } event_buffer;
    unsigned result = 0;

    if (!sync || sync->notify_fd < 0)
        return 0;
    if (sync->capture_terminal_pending) {
        sync->capture_terminal_pending = 0;
        sync->capture_active = 0;
        sync->capture_status_written = 0;
        sync->capture_last_state = -1;
    }
    for (;;) {
        ssize_t amount = read(sync->notify_fd, event_buffer.bytes,
                              sizeof(event_buffer.bytes));
        if (amount < 0) {
            if (errno == EINTR)
                continue;
            break;
        }
        if (amount == 0)
            break;
        size_t offset = 0;
        while (offset + sizeof(struct inotify_event) <= (size_t)amount) {
            const struct inotify_event *event =
                (const struct inotify_event *)(const void *)
                    (event_buffer.bytes + offset);
            if (event->len &&
                (event->mask & (IN_MOVED_TO | IN_CLOSE_WRITE | IN_CREATE))) {
                char request_id[DFU_CONTROLLER_PROFILE_SYNC_REQUEST_ID_MAX +
                                1u];
                if (strcmp(event->name,
                           DFU_CONTROLLER_PROFILE_APPLY_REQUEST_FILE) == 0 &&
                    profile_sync_read_request(
                        sync->directory,
                        DFU_CONTROLLER_PROFILE_APPLY_REQUEST_FILE,
                        request_id, sizeof(request_id)) == 0) {
                    memcpy(sync->apply_request_id, request_id,
                           sizeof(sync->apply_request_id));
                    result |= DFU_CONTROLLER_PROFILE_SYNC_APPLY_REQUESTED;
                }
                else if (!sync->capture_active &&
                         strcmp(event->name,
                                DFU_CONTROLLER_PROFILE_CAPTURE_REQUEST_FILE) ==
                             0 &&
                         profile_sync_read_request(
                             sync->directory,
                             DFU_CONTROLLER_PROFILE_CAPTURE_REQUEST_FILE,
                             request_id, sizeof(request_id)) == 0) {
                    memcpy(sync->capture_request_id, request_id,
                           sizeof(sync->capture_request_id));
                    dfu_controller_profile_capture_begin(
                        &sync->capture, DFU_CONTROLLER_CONTROL_A,
                        sync->physical_mask);
                    sync->capture_active = 1;
                    sync->capture_status_written = 0;
                    sync->capture_last_state = -1;
                    result |= DFU_CONTROLLER_PROFILE_SYNC_CAPTURE_STARTED;
                    profile_sync_write_capture_state(sync);
                }
            }
            offset += sizeof(struct inotify_event) + event->len;
        }
    }
    if (sync->capture_active) {
        dfu_controller_profile_capture_tick(&sync->capture, now_ns);
        profile_sync_write_capture_state(sync);
    }
    return result;
}

int dfu_controller_profile_sync_note_button(
    dfu_controller_profile_sync *sync, dfu_controller_control control,
    int down, uint64_t now_ns)
{
    uint64_t mask;

    if (!sync || (unsigned)control >= DFU_CONTROLLER_CONTROL_COUNT)
        return 0;
    mask = UINT64_C(1) << (unsigned)control;
    if (down)
        sync->physical_mask |= mask;
    else
        sync->physical_mask &= ~mask;
    if (!sync->capture_active)
        return 0;
    dfu_controller_profile_capture_button(&sync->capture, control, down,
                                          now_ns);
    profile_sync_write_capture_state(sync);
    return 1;
}

int dfu_controller_profile_sync_is_capturing(
    const dfu_controller_profile_sync *sync)
{
    return sync && sync->capture_active;
}

dfu_controller_profile_load_status dfu_controller_profile_sync_apply(
    const char *directory, dfu_controller_profile *profile,
    dfu_controller_profile_input *input,
    dfu_controller_profile_action_fn dispatch, void *opaque,
    int *profile_active)
{
    dfu_controller_profile default_profile;
    dfu_controller_profile_load_status status;

    if (!directory || !profile || !input)
        return DFU_CONTROLLER_PROFILE_INVALID_ARGUMENT;
    dfu_controller_profile_input_reset(input);
    status = dfu_controller_profile_load_selected(directory, profile);
    dfu_controller_profile_default(&default_profile);
    if (profile_active)
        *profile_active = !dfu_controller_profile_bindings_equal(
            profile, &default_profile);
    dfu_controller_profile_input_init(input, profile, dispatch, opaque);
    return status;
}

int dfu_controller_profile_sync_ack_apply(
    const dfu_controller_profile_sync *sync,
    dfu_controller_profile_load_status status,
    const dfu_controller_profile *profile)
{
    char contents[192];
    int amount;
    const char *state;

    if (!sync || !sync->directory[0] ||
        !profile_sync_request_id_valid(sync->apply_request_id) || !profile)
        return -1;
    state = status == DFU_CONTROLLER_PROFILE_LOADED ? "APPLIED"
                                                    : "DEFAULT_FALLBACK";
    amount = snprintf(contents, sizeof(contents),
                      "schema=1\nrequest=%s\nstate=%s\nprofile=%s\n",
                      sync->apply_request_id, state, profile->id);
    if (amount <= 0 || (size_t)amount >= sizeof(contents))
        return -1;
    return atomic_write(sync->directory,
                        DFU_CONTROLLER_PROFILE_APPLY_STATUS_FILE, contents,
                        (size_t)amount, 1);
}
