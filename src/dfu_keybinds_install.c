#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/types.h>
#include <unistd.h>

#ifndef O_CLOEXEC
#define O_CLOEXEC 0
#endif

#ifndef O_NOFOLLOW
#define O_NOFOLLOW 0
#endif

#ifndef RENAME_NOREPLACE
#define RENAME_NOREPLACE (1U)
#endif

#define DFU_KEYBINDS_MAX_BYTES (8U * 1024U * 1024U)
#define DFU_KEYBINDS_MAX_DEPTH 128U
#define DFU_KEYBINDS_MAX_REPLACEMENTS 16U

typedef enum {
    JSON_STRING,
    JSON_NUMBER,
    JSON_OBJECT,
    JSON_ARRAY,
    JSON_TRUE,
    JSON_FALSE,
    JSON_NULL
} json_type;

typedef struct json_value json_value;
typedef struct json_member json_member;
typedef struct json_object json_object;
typedef struct json_array json_array;

struct json_value {
    json_type type;
    size_t start;
    size_t end;
    union {
        char *string;
        json_object *object;
        json_array *array;
    } as;
};

struct json_member {
    char *key;
    size_t key_start;
    size_t key_end;
    json_value value;
};

struct json_object {
    json_member *members;
    size_t count;
};

struct json_array {
    json_value *items;
    size_t count;
};

typedef struct {
    const unsigned char *data;
    size_t length;
    size_t position;
    unsigned depth;
    char error[128];
} json_parser;

typedef struct {
    unsigned char *data;
    size_t length;
    json_value root;
    int fd;
    struct stat stat;
    bool has_fd;
} loaded_document;

typedef struct {
    const char *old_key;
    const char *new_key;
    const char *action;
} binding_transition;

typedef enum {
    KEYBINDS_CURRENT,
    KEYBINDS_STALE,
    KEYBINDS_SWAPPED,
    KEYBINDS_MIXED,
    KEYBINDS_CUSTOM
} keybinds_class;

typedef enum {
    REPLACEMENT_KEY,
    REPLACEMENT_VALUE,
    REPLACEMENT_RAW,
    REPLACEMENT_DELETE
} replacement_kind;

typedef struct {
    size_t start;
    size_t end;
    replacement_kind kind;
    const char *text;
    size_t text_length;
} replacement;

static const binding_transition transitions[] = {
    {"JoystickButton12", "JoystickButton16", "CharacterSheet"},
    {"JoystickButton14", "JoystickButton17", "Status"},
    {"JoystickButton15", "JoystickButton18", "AutoMap"},
    {"JoystickButton13", "JoystickButton19", "TravelMap"},
    {"JoystickAxis7Button0 + JoystickButton12",
     "JoystickAxis7Button0 + JoystickButton16", "GrabMode"},
    {"JoystickAxis7Button0 + JoystickButton14",
     "JoystickAxis7Button0 + JoystickButton17", "StealMode"},
    {"JoystickAxis7Button0 + JoystickButton15",
     "JoystickAxis7Button0 + JoystickButton18", "InfoMode"},
    {"JoystickAxis7Button0 + JoystickButton13",
     "JoystickAxis7Button0 + JoystickButton19", "TalkMode"},
};

/* The swapped build wrote X=swing and R2=ready into the secondary
 * dictionary. The D-pad transitions above are untouched by that swap, so the
 * card used to classify as CURRENT and stayed inverted. These are the packaged
 * values that repair restores. */
static const struct {
    const char *key;
    const char *value;
} swapped_pairs[] = {
    {"JoystickButton2", "ReadyWeapon"},
    {"JoystickAxis8Button0", "SwingWeapon"},
};

static void json_value_init(json_value *value)
{
    memset(value, 0, sizeof(*value));
}

static void json_value_free(json_value *value)
{
    size_t index;

    if (value == NULL) {
        return;
    }
    if (value->type == JSON_STRING) {
        free(value->as.string);
    } else if (value->type == JSON_OBJECT && value->as.object != NULL) {
        for (index = 0; index < value->as.object->count; ++index) {
            free(value->as.object->members[index].key);
            json_value_free(&value->as.object->members[index].value);
        }
        free(value->as.object->members);
        free(value->as.object);
    } else if (value->type == JSON_ARRAY && value->as.array != NULL) {
        for (index = 0; index < value->as.array->count; ++index) {
            json_value_free(&value->as.array->items[index]);
        }
        free(value->as.array->items);
        free(value->as.array);
    }
    json_value_init(value);
}

/* Partially parsed containers already own their completed children. */
static void json_object_free(json_object *object)
{
    json_value owner = { .type = JSON_OBJECT, .as.object = object };
    json_value_free(&owner);
}
static void json_array_free(json_array *array)
{
    json_value owner = { .type = JSON_ARRAY, .as.array = array };
    json_value_free(&owner);
}

static void loaded_document_free(loaded_document *document)
{
    if (document == NULL) {
        return;
    }
    if (document->has_fd) {
        close(document->fd);
    }
    json_value_free(&document->root);
    free(document->data);
    memset(document, 0, sizeof(*document));
    document->fd = -1;
}

static bool parser_fail(json_parser *parser, const char *message)
{
    if (parser->error[0] == '\0') {
        snprintf(parser->error, sizeof(parser->error), "%s", message);
    }
    return false;
}

static void parser_skip_whitespace(json_parser *parser)
{
    while (parser->position < parser->length &&
           (parser->data[parser->position] == ' ' ||
            parser->data[parser->position] == '\t' ||
            parser->data[parser->position] == '\n' ||
            parser->data[parser->position] == '\r')) {
        ++parser->position;
    }
}

static int hex_digit(unsigned char value)
{
    if (value >= '0' && value <= '9') {
        return (int)(value - '0');
    }
    if (value >= 'a' && value <= 'f') {
        return (int)(value - 'a' + 10);
    }
    if (value >= 'A' && value <= 'F') {
        return (int)(value - 'A' + 10);
    }
    return -1;
}

static bool append_byte(char **buffer, size_t *length, size_t *capacity,
                        unsigned char byte)
{
    char *expanded;
    size_t new_capacity;

    if (*length == *capacity) {
        new_capacity = *capacity == 0 ? 32 : *capacity * 2;
        if (new_capacity < *capacity || new_capacity > DFU_KEYBINDS_MAX_BYTES) {
            return false;
        }
        expanded = realloc(*buffer, new_capacity);
        if (expanded == NULL) {
            return false;
        }
        *buffer = expanded;
        *capacity = new_capacity;
    }
    (*buffer)[*length] = (char)byte;
    ++*length;
    return true;
}

static bool append_codepoint(char **buffer, size_t *length, size_t *capacity,
                             uint32_t codepoint)
{
    if (codepoint <= 0x7fU) {
        return append_byte(buffer, length, capacity, (unsigned char)codepoint);
    }
    if (codepoint <= 0x7ffU) {
        return append_byte(buffer, length, capacity,
                           (unsigned char)(0xc0U | (codepoint >> 6U))) &&
               append_byte(buffer, length, capacity,
                           (unsigned char)(0x80U | (codepoint & 0x3fU)));
    }
    if (codepoint <= 0xffffU) {
        return append_byte(buffer, length, capacity,
                           (unsigned char)(0xe0U | (codepoint >> 12U))) &&
               append_byte(buffer, length, capacity,
                           (unsigned char)(0x80U | ((codepoint >> 6U) & 0x3fU))) &&
               append_byte(buffer, length, capacity,
                           (unsigned char)(0x80U | (codepoint & 0x3fU)));
    }
    if (codepoint <= 0x10ffffU) {
        return append_byte(buffer, length, capacity,
                           (unsigned char)(0xf0U | (codepoint >> 18U))) &&
               append_byte(buffer, length, capacity,
                           (unsigned char)(0x80U | ((codepoint >> 12U) & 0x3fU))) &&
               append_byte(buffer, length, capacity,
                           (unsigned char)(0x80U | ((codepoint >> 6U) & 0x3fU))) &&
               append_byte(buffer, length, capacity,
                           (unsigned char)(0x80U | (codepoint & 0x3fU)));
    }
    return false;
}

static bool parse_hex_quad(json_parser *parser, uint32_t *value)
{
    size_t index;
    uint32_t result = 0;
    int digit;

    if (parser->length - parser->position < 4) {
        return parser_fail(parser, "short unicode escape");
    }
    for (index = 0; index < 4; ++index) {
        digit = hex_digit(parser->data[parser->position + index]);
        if (digit < 0) {
            return parser_fail(parser, "invalid unicode escape");
        }
        result = (result << 4U) | (uint32_t)digit;
    }
    parser->position += 4;
    *value = result;
    return true;
}

static bool parse_json_string(json_parser *parser, char **decoded,
                              size_t *start, size_t *end)
{
    char *buffer = NULL;
    size_t length = 0;
    size_t capacity = 0;
    uint32_t codepoint;
    uint32_t low_surrogate;
    unsigned char byte;
    size_t string_start;

    string_start = parser->position;
    if (parser->position >= parser->length ||
        parser->data[parser->position] != '"') {
        free(buffer);
        return parser_fail(parser, "string expected");
    }
    ++parser->position;
    while (parser->position < parser->length) {
        byte = parser->data[parser->position++];
        if (byte == '"') {
            if (!append_byte(&buffer, &length, &capacity, '\0')) {
                free(buffer);
                return parser_fail(parser, "string too large");
            }
            *decoded = buffer;
            *start = string_start;
            *end = parser->position;
            return true;
        }
        if (byte < 0x20U) {
            free(buffer);
            return parser_fail(parser, "control byte in string");
        }
        if (byte != '\\') {
            if (!append_byte(&buffer, &length, &capacity, byte)) {
                free(buffer);
                return parser_fail(parser, "string too large");
            }
            continue;
        }
        if (parser->position >= parser->length) {
            free(buffer);
            return parser_fail(parser, "short string escape");
        }
        byte = parser->data[parser->position++];
        switch (byte) {
        case '"':
        case '\\':
        case '/':
            if (!append_byte(&buffer, &length, &capacity, byte)) {
                free(buffer);
                return parser_fail(parser, "string too large");
            }
            break;
        case 'b':
            if (!append_byte(&buffer, &length, &capacity, '\b')) {
                free(buffer);
                return parser_fail(parser, "string too large");
            }
            break;
        case 'f':
            if (!append_byte(&buffer, &length, &capacity, '\f')) {
                free(buffer);
                return parser_fail(parser, "string too large");
            }
            break;
        case 'n':
            if (!append_byte(&buffer, &length, &capacity, '\n')) {
                free(buffer);
                return parser_fail(parser, "string too large");
            }
            break;
        case 'r':
            if (!append_byte(&buffer, &length, &capacity, '\r')) {
                free(buffer);
                return parser_fail(parser, "string too large");
            }
            break;
        case 't':
            if (!append_byte(&buffer, &length, &capacity, '\t')) {
                free(buffer);
                return parser_fail(parser, "string too large");
            }
            break;
        case 'u':
            if (!parse_hex_quad(parser, &codepoint)) {
                free(buffer);
                return false;
            }
            if (codepoint >= 0xd800U && codepoint <= 0xdbffU) {
                if (parser->length - parser->position < 6 ||
                    parser->data[parser->position] != '\\' ||
                    parser->data[parser->position + 1] != 'u') {
                    free(buffer);
                    return parser_fail(parser, "unpaired high surrogate");
                }
                parser->position += 2;
                if (!parse_hex_quad(parser, &low_surrogate) ||
                    low_surrogate < 0xdc00U || low_surrogate > 0xdfffU) {
                    free(buffer);
                    return parser_fail(parser, "invalid low surrogate");
                }
                codepoint = 0x10000U +
                            ((codepoint - 0xd800U) << 10U) +
                            (low_surrogate - 0xdc00U);
            } else if (codepoint >= 0xdc00U && codepoint <= 0xdfffU) {
                free(buffer);
                return parser_fail(parser, "unpaired low surrogate");
            }
            if (!append_codepoint(&buffer, &length, &capacity, codepoint)) {
                free(buffer);
                return parser_fail(parser, "string too large");
            }
            break;
        default:
            free(buffer);
            return parser_fail(parser, "unknown string escape");
        }
    }
    free(buffer);
    return parser_fail(parser, "unterminated string");
}

static bool parse_json_value(json_parser *parser, json_value *value,
                             unsigned depth);

static bool object_has_key(const json_object *object, const char *key)
{
    size_t index;

    for (index = 0; index < object->count; ++index) {
        if (strcmp(object->members[index].key, key) == 0) {
            return true;
        }
    }
    return false;
}

static bool parse_json_object(json_parser *parser, json_value *value,
                              unsigned depth)
{
    json_object *object;
    json_member member;
    char *key;
    size_t key_start;
    size_t key_end;

    object = calloc(1, sizeof(*object));
    if (object == NULL) {
        return parser_fail(parser, "out of memory");
    }
    ++parser->position;
    parser_skip_whitespace(parser);
    if (parser->position < parser->length &&
        parser->data[parser->position] == '}') {
        ++parser->position;
        value->type = JSON_OBJECT;
        value->as.object = object;
        return true;
    }
    for (;;) {
        parser_skip_whitespace(parser);
        if (!parse_json_string(parser, &key, &key_start, &key_end)) {
            json_object_free(object);
            return false;
        }
        if (object_has_key(object, key)) {
            free(key);
            json_object_free(object);
            return parser_fail(parser, "duplicate object key");
        }
        parser_skip_whitespace(parser);
        if (parser->position >= parser->length ||
            parser->data[parser->position] != ':') {
            free(key);
            json_object_free(object);
            return parser_fail(parser, "colon expected");
        }
        ++parser->position;
        parser_skip_whitespace(parser);
        json_value_init(&member.value);
        if (!parse_json_value(parser, &member.value, depth + 1U)) {
            free(key);
            json_object_free(object);
            return false;
        }
        member.key = key;
        member.key_start = key_start;
        member.key_end = key_end;
        {
            json_member *expanded = realloc(
                object->members, (object->count + 1U) * sizeof(*expanded));
            if (expanded == NULL) {
                free(member.key);
                json_value_free(&member.value);
                json_object_free(object);
                return parser_fail(parser, "out of memory");
            }
            object->members = expanded;
        }
        object->members[object->count++] = member;
        parser_skip_whitespace(parser);
        if (parser->position >= parser->length) {
            json_value value_to_free;
            json_value_init(&value_to_free);
            value_to_free.type = JSON_OBJECT;
            value_to_free.as.object = object;
            json_value_free(&value_to_free);
            return parser_fail(parser, "unterminated object");
        }
        if (parser->data[parser->position] == '}') {
            ++parser->position;
            value->type = JSON_OBJECT;
            value->as.object = object;
            return true;
        }
        if (parser->data[parser->position] != ',') {
            json_value value_to_free;
            json_value_init(&value_to_free);
            value_to_free.type = JSON_OBJECT;
            value_to_free.as.object = object;
            json_value_free(&value_to_free);
            return parser_fail(parser, "comma expected in object");
        }
        ++parser->position;
    }
}

static bool parse_json_array(json_parser *parser, json_value *value,
                             unsigned depth)
{
    json_array *array;
    json_value item;

    array = calloc(1, sizeof(*array));
    if (array == NULL) {
        return parser_fail(parser, "out of memory");
    }
    ++parser->position;
    parser_skip_whitespace(parser);
    if (parser->position < parser->length &&
        parser->data[parser->position] == ']') {
        ++parser->position;
        value->type = JSON_ARRAY;
        value->as.array = array;
        return true;
    }
    for (;;) {
        parser_skip_whitespace(parser);
        json_value_init(&item);
        if (!parse_json_value(parser, &item, depth + 1U)) {
            json_array_free(array);
            return false;
        }
        {
            json_value *expanded = realloc(
                array->items, (array->count + 1U) * sizeof(*expanded));
            if (expanded == NULL) {
                json_value_free(&item);
                json_array_free(array);
                return parser_fail(parser, "out of memory");
            }
            array->items = expanded;
        }
        array->items[array->count++] = item;
        parser_skip_whitespace(parser);
        if (parser->position >= parser->length) {
            json_value value_to_free;
            json_value_init(&value_to_free);
            value_to_free.type = JSON_ARRAY;
            value_to_free.as.array = array;
            json_value_free(&value_to_free);
            return parser_fail(parser, "unterminated array");
        }
        if (parser->data[parser->position] == ']') {
            ++parser->position;
            value->type = JSON_ARRAY;
            value->as.array = array;
            return true;
        }
        if (parser->data[parser->position] != ',') {
            json_value value_to_free;
            json_value_init(&value_to_free);
            value_to_free.type = JSON_ARRAY;
            value_to_free.as.array = array;
            json_value_free(&value_to_free);
            return parser_fail(parser, "comma expected in array");
        }
        ++parser->position;
    }
}

static bool parse_json_number(json_parser *parser, json_value *value)
{
    size_t start = parser->position;
    size_t digits = 0;

    if (parser->data[parser->position] == '-') {
        ++parser->position;
    }
    if (parser->position >= parser->length) {
        return parser_fail(parser, "invalid number");
    }
    if (parser->data[parser->position] == '0') {
        ++parser->position;
    } else {
        if (parser->data[parser->position] < '1' ||
            parser->data[parser->position] > '9') {
            return parser_fail(parser, "invalid number");
        }
        while (parser->position < parser->length &&
               isdigit(parser->data[parser->position])) {
            ++parser->position;
            ++digits;
        }
    }
    if (parser->position < parser->length && parser->data[parser->position] == '.') {
        ++parser->position;
        while (parser->position < parser->length &&
               isdigit(parser->data[parser->position])) {
            ++parser->position;
            ++digits;
        }
        if (digits == 0) {
            return parser_fail(parser, "invalid fractional number");
        }
    }
    if (parser->position < parser->length &&
        (parser->data[parser->position] == 'e' ||
         parser->data[parser->position] == 'E')) {
        ++parser->position;
        if (parser->position < parser->length &&
            (parser->data[parser->position] == '+' ||
             parser->data[parser->position] == '-')) {
            ++parser->position;
        }
        digits = 0;
        while (parser->position < parser->length &&
               isdigit(parser->data[parser->position])) {
            ++parser->position;
            ++digits;
        }
        if (digits == 0) {
            return parser_fail(parser, "invalid exponent");
        }
    }
    value->type = JSON_NUMBER;
    value->start = start;
    value->end = parser->position;
    return true;
}

static bool parse_literal(json_parser *parser, json_value *value,
                          const char *literal, json_type type)
{
    size_t literal_length = strlen(literal);

    if (parser->length - parser->position < literal_length ||
        memcmp(parser->data + parser->position, literal, literal_length) != 0) {
        return parser_fail(parser, "invalid literal");
    }
    parser->position += literal_length;
    value->type = type;
    return true;
}

static bool parse_json_value(json_parser *parser, json_value *value,
                             unsigned depth)
{
    unsigned char byte;
    size_t start;
    size_t end;
    char *decoded;

    if (depth > DFU_KEYBINDS_MAX_DEPTH) {
        return parser_fail(parser, "JSON nesting limit exceeded");
    }
    parser_skip_whitespace(parser);
    if (parser->position >= parser->length) {
        return parser_fail(parser, "value expected");
    }
    start = parser->position;
    byte = parser->data[parser->position];
    if (byte == '"') {
        if (!parse_json_string(parser, &decoded, &start, &end)) {
            return false;
        }
        value->type = JSON_STRING;
        value->start = start;
        value->end = end;
        value->as.string = decoded;
        return true;
    }
    if (byte == '{') {
        value->start = start;
        if (!parse_json_object(parser, value, depth)) {
            return false;
        }
        value->end = parser->position;
        return true;
    }
    if (byte == '[') {
        value->start = start;
        if (!parse_json_array(parser, value, depth)) {
            return false;
        }
        value->end = parser->position;
        return true;
    }
    if (byte == '-' || (byte >= '0' && byte <= '9')) {
        return parse_json_number(parser, value);
    }
    if (byte == 't') {
        value->start = start;
        if (!parse_literal(parser, value, "true", JSON_TRUE)) {
            return false;
        }
        value->start = start;
        value->end = parser->position;
        return true;
    }
    if (byte == 'f') {
        value->start = start;
        if (!parse_literal(parser, value, "false", JSON_FALSE)) {
            return false;
        }
        value->start = start;
        value->end = parser->position;
        return true;
    }
    if (byte == 'n') {
        value->start = start;
        if (!parse_literal(parser, value, "null", JSON_NULL)) {
            return false;
        }
        value->start = start;
        value->end = parser->position;
        return true;
    }
    return parser_fail(parser, "unexpected JSON value");
}

static json_member *find_member(json_value *object_value, const char *key)
{
    size_t index;
    json_object *object;

    if (object_value == NULL || object_value->type != JSON_OBJECT) {
        return NULL;
    }
    object = object_value->as.object;
    for (index = 0; index < object->count; ++index) {
        if (strcmp(object->members[index].key, key) == 0) {
            return &object->members[index];
        }
    }
    return NULL;
}

static bool string_value_is(const json_member *member, const char *expected)
{
    return member != NULL && member->value.type == JSON_STRING &&
           strcmp(member->value.as.string, expected) == 0;
}

static bool member_value_is(json_value *object, const char *key,
                            const char *value)
{
    return string_value_is(find_member(object, key), value);
}

static bool validate_document(const unsigned char *data, size_t length,
                              json_value *root, char *reason,
                              size_t reason_size)
{
    json_parser parser;

    memset(&parser, 0, sizeof(parser));
    parser.data = data;
    parser.length = length;
    json_value_init(root);
    if (!parse_json_value(&parser, root, 0)) {
        snprintf(reason, reason_size, "%s",
                 parser.error[0] == '\0' ? "invalid JSON" : parser.error);
        json_value_free(root);
        return false;
    }
    parser_skip_whitespace(&parser);
    if (parser.position != parser.length) {
        json_value_free(root);
        snprintf(reason, reason_size, "trailing JSON data");
        return false;
    }
    return true;
}

static bool load_document(const char *path, bool keep_fd,
                          loaded_document *document, char *reason,
                          size_t reason_size)
{
    struct stat initial_stat;
    ssize_t received;
    size_t offset = 0;
    int fd;

    memset(document, 0, sizeof(*document));
    document->fd = -1;
    if (lstat(path, &initial_stat) != 0) {
        snprintf(reason, reason_size, "cannot stat input");
        return false;
    }
    if (!S_ISREG(initial_stat.st_mode)) {
        snprintf(reason, reason_size, "input is not a regular file");
        return false;
    }
    if ((uintmax_t)initial_stat.st_size > DFU_KEYBINDS_MAX_BYTES) {
        snprintf(reason, reason_size, "input exceeds size limit");
        return false;
    }
    fd = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    if (fd < 0) {
        snprintf(reason, reason_size, "cannot open input");
        return false;
    }
    if (fstat(fd, &document->stat) != 0 ||
        !S_ISREG(document->stat.st_mode) ||
        document->stat.st_dev != initial_stat.st_dev ||
        document->stat.st_ino != initial_stat.st_ino ||
        document->stat.st_size != initial_stat.st_size) {
        close(fd);
        snprintf(reason, reason_size, "input changed while opening");
        return false;
    }
    document->length = (size_t)document->stat.st_size;
    document->data = malloc(document->length + 1U);
    if (document->data == NULL) {
        close(fd);
        snprintf(reason, reason_size, "out of memory");
        return false;
    }
    while (offset < document->length) {
        received = read(fd, document->data + offset, document->length - offset);
        if (received < 0 && errno == EINTR) {
            continue;
        }
        if (received <= 0) {
            close(fd);
            free(document->data);
            document->data = NULL;
            snprintf(reason, reason_size, "cannot read input");
            return false;
        }
        offset += (size_t)received;
    }
    document->data[document->length] = '\0';
    if (!validate_document(document->data, document->length, &document->root,
                           reason, reason_size)) {
        close(fd);
        document->fd = -1;
        free(document->data);
        document->data = NULL;
        return false;
    }
    if (keep_fd) {
        document->fd = fd;
        document->has_fd = true;
    } else {
        close(fd);
    }
    return true;
}

static bool classify_secondary(json_value *secondary, keybinds_class *result)
{
    size_t index;
    bool old_present = true;
    bool new_present = true;
    bool old_any = false;
    bool new_any = false;
    json_member *member;

    if (secondary == NULL || secondary->type != JSON_OBJECT ||
        secondary->as.object->count == 0) {
        return false;
    }
    for (index = 0; index < sizeof(transitions) / sizeof(transitions[0]);
         ++index) {
        member = find_member(secondary, transitions[index].old_key);
        if (member != NULL) {
            old_any = true;
            if (!string_value_is(member, transitions[index].action)) {
                *result = KEYBINDS_CUSTOM;
                return true;
            }
        } else {
            old_present = false;
        }
        member = find_member(secondary, transitions[index].new_key);
        if (member != NULL) {
            new_any = true;
            if (!string_value_is(member, transitions[index].action)) {
                *result = KEYBINDS_CUSTOM;
                return true;
            }
        } else {
            new_present = false;
        }
    }
    /* A swapped card keeps the D-pad route intact and only inverts X/R2, so
     * the transitions above cannot see it. Recognise it by its own values
     * before falling through to CURRENT. */
    if (member_value_is(secondary, "JoystickButton2", "SwingWeapon") ||
        member_value_is(secondary, "JoystickAxis8Button0", "ReadyWeapon")) {
        *result = KEYBINDS_SWAPPED;
        return true;
    }
    if (old_present && !new_any) {
        *result = KEYBINDS_STALE;
    } else if (new_present && !old_any) {
        *result = KEYBINDS_CURRENT;
    } else if (old_present && new_present) {
        /* Both complete routes with the packaged actions: a card written by a
         * build that added the new D-pad keys without dropping the old ones.
         * Keeping it leaves two keys per action, and the old 12..15 route wins
         * nothing, so the whole D-pad stays dead.  Repair drops the old keys. */
        *result = KEYBINDS_MIXED;
    } else {
        *result = KEYBINDS_CUSTOM;
    }
    return true;
}

static bool validate_default_document(const loaded_document *document,
                                      json_member **secondary,
                                      char *reason, size_t reason_size)
{
    json_member *member;
    keybinds_class classification;

    if (document->root.type != JSON_OBJECT) {
        snprintf(reason, reason_size, "default root is not an object");
        return false;
    }
    member = find_member((json_value *)&document->root,
                         "secondaryActionKeyBinds");
    if (member == NULL || member->value.type != JSON_OBJECT ||
        !classify_secondary(&member->value, &classification) ||
        classification != KEYBINDS_CURRENT) {
        snprintf(reason, reason_size, "default does not contain current route");
        return false;
    }
    *secondary = member;
    return true;
}

static bool same_timespec(struct timespec left, struct timespec right)
{
    return left.tv_sec == right.tv_sec && left.tv_nsec == right.tv_nsec;
}

static bool same_snapshot(const struct stat *left, const struct stat *right)
{
    return left->st_dev == right->st_dev && left->st_ino == right->st_ino &&
           left->st_size == right->st_size &&
           same_timespec(left->st_mtim, right->st_mtim) &&
           same_timespec(left->st_ctim, right->st_ctim);
}

static bool parent_path(const char *path, char **parent)
{
    const char *slash = strrchr(path, '/');
    size_t length;

    if (slash == NULL) {
        *parent = strdup(".");
        return *parent != NULL;
    }
    length = slash == path ? 1U : (size_t)(slash - path);
    *parent = malloc(length + 1U);
    if (*parent == NULL) {
        return false;
    }
    memcpy(*parent, path, length);
    (*parent)[length] = '\0';
    return true;
}

static bool check_parent_directory(const char *path, char *reason,
                                   size_t reason_size)
{
    char *parent;
    struct stat parent_stat;
    bool valid;

    if (!parent_path(path, &parent)) {
        snprintf(reason, reason_size, "out of memory");
        return false;
    }
    valid = lstat(parent, &parent_stat) == 0 && S_ISDIR(parent_stat.st_mode);
    free(parent);
    if (!valid) {
        snprintf(reason, reason_size, "target parent is unavailable");
    }
    return valid;
}

static bool write_all(int fd, const unsigned char *data, size_t length)
{
    ssize_t written;
    size_t offset = 0;

    while (offset < length) {
        written = write(fd, data + offset, length - offset);
        if (written < 0 && errno == EINTR) {
            continue;
        }
        if (written <= 0) {
            return false;
        }
        offset += (size_t)written;
    }
    return true;
}

static bool preserve_owner(int fd, const struct stat *source)
{
    struct stat temporary;

    if (fstat(fd, &temporary) != 0) {
        return false;
    }
    if (temporary.st_uid == source->st_uid && temporary.st_gid == source->st_gid) {
        return true;
    }
    return fchown(fd, source->st_uid, source->st_gid) == 0;
}

static bool fsync_parent(const char *path)
{
    char *parent;
    int fd;
    bool result;

    if (!parent_path(path, &parent)) {
        return false;
    }
    fd = open(parent, O_RDONLY | O_CLOEXEC | O_DIRECTORY);
    free(parent);
    if (fd < 0) {
        return false;
    }
    result = fsync(fd) == 0 || errno == EINVAL || errno == ENOTSUP ||
             errno == EOPNOTSUPP;
    close(fd);
    return result;
}

static int rename_without_replace(const char *temporary, const char *target)
{
    struct stat target_stat;

#ifdef SYS_renameat2
    if (syscall(SYS_renameat2, AT_FDCWD, temporary, AT_FDCWD, target,
                RENAME_NOREPLACE) == 0) {
        return 0;
    }
    if (errno != ENOSYS && errno != EINVAL && errno != ENOTSUP &&
        errno != EOPNOTSUPP) {
        return -1;
    }
#endif
    if (link(temporary, target) == 0) {
        if (unlink(temporary) == 0) {
            return 0;
        }
        return -1;
    }
    if (errno == EEXIST) {
        return -1;
    }
    if (lstat(target, &target_stat) == 0) {
        errno = EEXIST;
        return -1;
    }
    if (errno != ENOENT) {
        return -1;
    }
    return rename(temporary, target);
}

static bool atomic_write(const char *path, const unsigned char *data,
                         size_t length, mode_t mode,
                         const struct stat *preserve,
                         const struct stat *expected, int source_fd,
                         bool replace_existing, char *reason,
                         size_t reason_size)
{
    char *parent;
    char *temporary;
    const char *basename;
    size_t template_length;
    int fd;
    int saved_errno;
    bool installed = false;
    struct stat current;

    if (!parent_path(path, &parent)) {
        snprintf(reason, reason_size, "out of memory");
        return false;
    }
    basename = strrchr(path, '/');
    basename = basename == NULL ? path : basename + 1;
    template_length = strlen(parent) + strlen(basename) + 32U;
    temporary = malloc(template_length);
    if (temporary == NULL) {
        free(parent);
        snprintf(reason, reason_size, "out of memory");
        return false;
    }
    snprintf(temporary, template_length, "%s/.%s.dfu-keybinds-XXXXXX",
             parent, basename);
    free(parent);
    fd = mkstemp(temporary);
    if (fd < 0) {
        free(temporary);
        snprintf(reason, reason_size, "cannot create atomic temporary");
        return false;
    }
    /* A filesystem may reject chmod (FAT/exFAT mounts, some fuse drivers).
     * The file is still correct; only its mode is advisory there. */
    int mode_applied = fchmod(fd, mode & 07777U) == 0;
    int mode_errno = mode_applied ? 0 : errno;
    if ((!mode_applied && mode_errno != ENOTSUP && mode_errno != EOPNOTSUPP &&
         mode_errno != EINVAL && mode_errno != EPERM) ||
        (preserve != NULL && !preserve_owner(fd, preserve)) ||
        !write_all(fd, data, length) || fsync(fd) != 0 || close(fd) != 0) {
        saved_errno = errno;
        close(fd);
        unlink(temporary);
        free(temporary);
        errno = saved_errno;
        snprintf(reason, reason_size, "cannot write atomic temporary");
        return false;
    }
    fd = -1;
    if (replace_existing) {
        if (expected == NULL || source_fd < 0 || fstat(source_fd, &current) != 0 ||
            !same_snapshot(expected, &current) || lstat(path, &current) != 0 ||
            !same_snapshot(expected, &current)) {
            unlink(temporary);
            free(temporary);
            snprintf(reason, reason_size, "target changed before replacement");
            return false;
        }
        if (rename(temporary, path) != 0) {
            unlink(temporary);
            free(temporary);
            snprintf(reason, reason_size, "cannot atomically replace target");
            return false;
        }
        installed = true;
    } else if (rename_without_replace(temporary, path) != 0) {
        unlink(temporary);
        free(temporary);
        snprintf(reason, reason_size, "target appeared during installation");
        return false;
    } else {
        installed = true;
    }
    free(temporary);
    if (!installed || !fsync_parent(path)) {
        snprintf(reason, reason_size, "cannot sync installed target");
        return false;
    }
    return true;
}

static bool output_append(unsigned char *output, size_t output_capacity,
                          size_t *output_length, const unsigned char *data,
                          size_t length)
{
    if (*output_length > output_capacity || length > output_capacity - *output_length) {
        return false;
    }
    memcpy(output + *output_length, data, length);
    *output_length += length;
    return true;
}

static int replacement_compare(const void *left_pointer,
                               const void *right_pointer)
{
    const replacement *left = left_pointer;
    const replacement *right = right_pointer;

    if (left->start < right->start) {
        return -1;
    }
    if (left->start > right->start) {
        return 1;
    }
    return 0;
}

static bool build_stale_output(const loaded_document *document,
                               json_value *secondary, unsigned char **output,
                               size_t *output_length, char *reason,
                               size_t reason_size)
{
    replacement replacements[DFU_KEYBINDS_MAX_REPLACEMENTS];
    size_t replacement_count = 0;
    size_t index;
    size_t cursor = 0;
    size_t capacity;
    size_t length = 0;
    json_member *member;
    replacement *current;
    unsigned char *result;

    capacity = document->length + 512U;
    if (capacity < document->length) {
        snprintf(reason, reason_size, "output too large");
        return false;
    }
    result = malloc(capacity);
    if (result == NULL) {
        snprintf(reason, reason_size, "out of memory");
        return false;
    }
    for (index = 0; index < sizeof(transitions) / sizeof(transitions[0]);
         ++index) {
        member = find_member(secondary, transitions[index].old_key);
        if (member == NULL || replacement_count + 2U >
                                 DFU_KEYBINDS_MAX_REPLACEMENTS) {
            free(result);
            snprintf(reason, reason_size, "stale route changed while writing");
            return false;
        }
        replacements[replacement_count++] = (replacement){
            member->key_start, member->key_end, REPLACEMENT_KEY,
            transitions[index].new_key,
            strlen(transitions[index].new_key)};
        replacements[replacement_count++] = (replacement){
            member->value.start, member->value.end, REPLACEMENT_VALUE,
            transitions[index].action, strlen(transitions[index].action)};
    }
    qsort(replacements, replacement_count, sizeof(replacements[0]),
          replacement_compare);
    for (index = 0; index < replacement_count; ++index) {
        current = &replacements[index];
        if (current->start < cursor || current->end < current->start ||
            current->end > document->length ||
            !output_append(result, capacity, &length, document->data + cursor,
                           current->start - cursor) ||
            !output_append(result, capacity, &length,
                           (const unsigned char *)"\"", 1U) ||
            !output_append(result, capacity, &length,
                           (const unsigned char *)current->text,
                           current->text_length) ||
            !output_append(result, capacity, &length,
                           (const unsigned char *)"\"", 1U)) {
            free(result);
            snprintf(reason, reason_size, "output too large or overlapping");
            return false;
        }
        cursor = current->end;
    }
    if (!output_append(result, capacity, &length, document->data + cursor,
                       document->length - cursor)) {
        free(result);
        snprintf(reason, reason_size, "output too large");
        return false;
    }
    *output = result;
    *output_length = length;
    return true;
}

static bool build_swapped_output(const loaded_document *document,
                                 json_value *secondary, unsigned char **output,
                                 size_t *output_length, char *reason,
                                 size_t reason_size)
{
    replacement replacements[8];
    size_t replacement_count = 0;
    size_t index;
    size_t cursor = 0;
    size_t capacity;
    size_t length = 0;
    json_member *member;
    replacement *current;
    unsigned char *result;

    for (index = 0; index < sizeof(swapped_pairs) / sizeof(swapped_pairs[0]);
         ++index) {
        member = find_member(secondary, swapped_pairs[index].key);
        if (member == NULL || member->value.type != JSON_STRING ||
            string_value_is(member, swapped_pairs[index].value))
            continue;
        replacements[replacement_count++] = (replacement){
            member->value.start, member->value.end, REPLACEMENT_VALUE,
            swapped_pairs[index].value, strlen(swapped_pairs[index].value)};
    }
    if (replacement_count == 0) {
        snprintf(reason, reason_size, "swapped pair not present");
        return false;
    }
    capacity = document->length + 512U;
    if (capacity < document->length) {
        snprintf(reason, reason_size, "output too large");
        return false;
    }
    result = malloc(capacity);
    if (result == NULL) {
        snprintf(reason, reason_size, "out of memory");
        return false;
    }
    qsort(replacements, replacement_count, sizeof(replacements[0]),
          replacement_compare);
    for (index = 0; index < replacement_count; ++index) {
        current = &replacements[index];
        if (current->start < cursor || current->end < current->start ||
            current->end > document->length ||
            !output_append(result, capacity, &length, document->data + cursor,
                           current->start - cursor) ||
            !output_append(result, capacity, &length,
                           (const unsigned char *)"\"", 1U) ||
            !output_append(result, capacity, &length,
                           (const unsigned char *)current->text,
                           current->text_length) ||
            !output_append(result, capacity, &length,
                           (const unsigned char *)"\"", 1U)) {
            free(result);
            snprintf(reason, reason_size, "output too large or overlapping");
            return false;
        }
        cursor = current->end;
    }
    if (!output_append(result, capacity, &length, document->data + cursor,
                       document->length - cursor)) {
        free(result);
        snprintf(reason, reason_size, "output too large");
        return false;
    }
    *output = result;
    *output_length = length;
    return true;
}

static bool build_mixed_output(const loaded_document *document,
                               json_value *secondary, unsigned char **output,
                               size_t *output_length, char *reason,
                               size_t reason_size)
{
    replacement replacements[DFU_KEYBINDS_MAX_REPLACEMENTS];
    size_t replacement_count = 0;
    size_t index;
    size_t cursor = 0;
    size_t capacity;
    size_t length = 0;
    json_member *member;
    replacement *current;
    unsigned char *result;

    {
        json_object *object = secondary->as.object;
        size_t count = object->count;
        unsigned char *is_old;
        size_t scan;

        is_old = calloc(count == 0 ? 1U : count, 1U);
        if (is_old == NULL) {
            snprintf(reason, reason_size, "out of memory");
            return false;
        }
        for (scan = 0; scan < count; ++scan) {
            size_t transition;

            for (transition = 0;
                 transition < sizeof(transitions) / sizeof(transitions[0]);
                 ++transition) {
                if (strcmp(object->members[scan].key,
                           transitions[transition].old_key) == 0) {
                    is_old[scan] = 1U;
                    break;
                }
            }
        }
        for (scan = 0; scan < count; ++scan) {
            size_t start;
            size_t end;
            bool tail_run = true;
            bool run_start;
            size_t later;

            if (!is_old[scan])
                continue;
            member = &object->members[scan];
            start = member->key_start;
            end = member->value.end;
            run_start = scan == 0 || !is_old[scan - 1];
            for (later = scan + 1; later < count; ++later) {
                if (!is_old[later]) {
                    tail_run = false;
                    break;
                }
            }
            /* Take the following separator when there is one; a run that
             * reaches the end of the object also takes the comma before its
             * first member, which otherwise becomes a trailing comma. */
            if (scan + 1 < count) {
                while (end < document->length &&
                       (document->data[end] == ' ' ||
                        document->data[end] == '\t'))
                    ++end;
                if (end < document->length && document->data[end] == ',')
                    ++end;
            }
            if (tail_run && run_start) {
                while (start > 0 && isspace(document->data[start - 1]))
                    --start;
                if (start > 0 && document->data[start - 1] == ',')
                    --start;
            }
            if (replacement_count >= DFU_KEYBINDS_MAX_REPLACEMENTS) {
                free(is_old);
                snprintf(reason, reason_size, "mixed route too large");
                return false;
            }
            replacements[replacement_count++] =
                (replacement){start, end, REPLACEMENT_DELETE, NULL, 0};
        }
        free(is_old);
    }
    if (replacement_count == 0) {
        snprintf(reason, reason_size, "mixed route not present");
        return false;
    }
    capacity = document->length + 1U;
    if (capacity < document->length) {
        snprintf(reason, reason_size, "output too large");
        return false;
    }
    result = malloc(capacity);
    if (result == NULL) {
        snprintf(reason, reason_size, "out of memory");
        return false;
    }
    qsort(replacements, replacement_count, sizeof(replacements[0]),
          replacement_compare);
    /* Adjacent old members share the comma between them, so their ranges can
     * touch or overlap by one byte; merge before emitting. */
    {
        size_t merged = 0;

        for (index = 0; index < replacement_count; ++index) {
            if (merged > 0 &&
                replacements[index].start <= replacements[merged - 1].end) {
                if (replacements[index].end > replacements[merged - 1].end)
                    replacements[merged - 1].end = replacements[index].end;
            } else {
                replacements[merged++] = replacements[index];
            }
        }
        replacement_count = merged;
    }
    for (index = 0; index < replacement_count; ++index) {
        current = &replacements[index];
        if (current->start < cursor || current->end < current->start ||
            current->end > document->length ||
            !output_append(result, capacity, &length, document->data + cursor,
                           current->start - cursor)) {
            free(result);
            snprintf(reason, reason_size, "output too large or overlapping");
            return false;
        }
        cursor = current->end;
    }
    if (!output_append(result, capacity, &length, document->data + cursor,
                       document->length - cursor)) {
        free(result);
        snprintf(reason, reason_size, "output too large");
        return false;
    }
    *output = result;
    *output_length = length;
    return true;
}

static bool build_defaulted_output(const loaded_document *document,
                                   const json_member *secondary,
                                   const loaded_document *default_document,
                                   const json_member *default_secondary,
                                   unsigned char **output, size_t *output_length,
                                   char *reason, size_t reason_size)
{
    size_t insertion_start;
    size_t prefix_length = 0;
    size_t suffix_start;
    size_t default_length;
    size_t extra;
    size_t capacity;
    size_t length = 0;
    unsigned char *result;
    const char *member_prefix = "\"secondaryActionKeyBinds\":";
    const char *comma = ",";
    bool add_member = secondary == NULL;

    if (add_member) {
        insertion_start = document->root.end - 1U;
        prefix_length = document->root.as.object->count == 0 ? 0U : 1U;
        suffix_start = insertion_start;
        default_length = default_secondary->value.end -
                         default_secondary->value.start;
        extra = prefix_length + strlen(member_prefix) + default_length;
    } else {
        insertion_start = secondary->value.start;
        suffix_start = secondary->value.end;
        default_length = default_secondary->value.end -
                         default_secondary->value.start;
        extra = default_length - (suffix_start - insertion_start);
    }
    if (add_member && document->root.type != JSON_OBJECT) {
        snprintf(reason, reason_size, "target root is not an object");
        return false;
    }
    if (extra > DFU_KEYBINDS_MAX_BYTES || document->length > DFU_KEYBINDS_MAX_BYTES - extra) {
        snprintf(reason, reason_size, "output exceeds size limit");
        return false;
    }
    capacity = document->length + extra + 1U;
    result = malloc(capacity);
    if (result == NULL) {
        snprintf(reason, reason_size, "out of memory");
        return false;
    }
    if (!output_append(result, capacity, &length, document->data,
                       insertion_start) ||
        (add_member && prefix_length != 0U &&
         !output_append(result, capacity, &length,
                        (const unsigned char *)comma, 1U)) ||
        (add_member &&
         !output_append(result, capacity, &length,
                        (const unsigned char *)member_prefix,
                        strlen(member_prefix))) ||
        !output_append(result, capacity, &length,
                       default_document->data + default_secondary->value.start,
                       default_length) ||
        !output_append(result, capacity, &length, document->data + suffix_start,
                       document->length - suffix_start)) {
        free(result);
        snprintf(reason, reason_size, "output too large");
        return false;
    }
    *output = result;
    *output_length = length;
    return true;
}

/* A card written by an older package can hold the current D-pad route while
 * missing combinations added later, so it classified as CURRENT and was never
 * completed.  Insert only the packaged entries the file lacks; an entry the
 * player already owns is never rewritten or reordered. */
static bool build_topup_output(const unsigned char *data, size_t length,
                               const loaded_document *default_document,
                               const json_value *default_secondary,
                               unsigned char **output, size_t *output_length,
                               size_t *added_count, char *reason,
                               size_t reason_size)
{
    json_value root;
    json_member *secondary;
    size_t index;
    size_t missing = 0;
    size_t added = 0;
    size_t extra = 0;
    size_t insert_at;
    size_t capacity;
    size_t written = 0;
    unsigned char *result;
    bool empty_target;

    *output = NULL;
    *output_length = 0;
    *added_count = 0;
    if (!validate_document(data, length, &root, reason, reason_size)) {
        return false;
    }
    if (root.type != JSON_OBJECT) {
        json_value_free(&root);
        snprintf(reason, reason_size, "target root is not an object");
        return false;
    }
    secondary = find_member(&root, "secondaryActionKeyBinds");
    if (secondary == NULL || secondary->value.type != JSON_OBJECT) {
        /* The defaulted route owns a missing or null dictionary. */
        json_value_free(&root);
        return true;
    }
    for (index = 0; index < default_secondary->as.object->count; ++index) {
        json_member *candidate = &default_secondary->as.object->members[index];

        if (candidate->value.type != JSON_STRING ||
            find_member(&secondary->value, candidate->key) != NULL) {
            continue;
        }
        extra += candidate->value.end - candidate->key_start + 1U;
        ++missing;
    }
    if (missing == 0) {
        json_value_free(&root);
        return true;
    }
    if (extra > DFU_KEYBINDS_MAX_BYTES ||
        length > DFU_KEYBINDS_MAX_BYTES - extra) {
        json_value_free(&root);
        snprintf(reason, reason_size, "output exceeds size limit");
        return false;
    }
    insert_at = secondary->value.start + 1U;
    capacity = length + extra + 1U;
    result = malloc(capacity);
    if (result == NULL) {
        json_value_free(&root);
        snprintf(reason, reason_size, "out of memory");
        return false;
    }
    empty_target = secondary->value.as.object->count == 0;
    if (!output_append(result, capacity, &written, data, insert_at)) {
        free(result);
        json_value_free(&root);
        snprintf(reason, reason_size, "output too large");
        return false;
    }
    for (index = 0; index < default_secondary->as.object->count; ++index) {
        json_member *candidate = &default_secondary->as.object->members[index];
        size_t raw_length;

        if (candidate->value.type != JSON_STRING ||
            find_member(&secondary->value, candidate->key) != NULL) {
            continue;
        }
        raw_length = candidate->value.end - candidate->key_start;
        if (!output_append(result, capacity, &written,
                           default_document->data + candidate->key_start,
                           raw_length)) {
            free(result);
            json_value_free(&root);
            snprintf(reason, reason_size, "output too large");
            return false;
        }
        ++added;
        if ((!empty_target || added < missing) &&
            !output_append(result, capacity, &written,
                           (const unsigned char *)",", 1U)) {
            free(result);
            json_value_free(&root);
            snprintf(reason, reason_size, "output too large");
            return false;
        }
    }
    if (!output_append(result, capacity, &written, data + insert_at,
                       length - insert_at)) {
        free(result);
        json_value_free(&root);
        snprintf(reason, reason_size, "output too large");
        return false;
    }
    json_value_free(&root);
    *output = result;
    *output_length = written;
    *added_count = added;
    return true;
}

static void print_status(const char *status, const char *target,
                         const char *reason)
{
    if (reason == NULL) {
        printf("keybinds=%s target=%s\n", status, target);
    } else {
        fprintf(stderr, "keybinds=%s target=%s warning=%s\n", status, target,
                reason);
    }
}

static void usage(const char *program)
{
    fprintf(stderr, "usage: %s --default PATH --target PATH\n", program);
}

int main(int argc, char **argv)
{
    const char *default_path = NULL;
    const char *target_path = NULL;
    loaded_document default_document;
    loaded_document target_document;
    json_member *default_secondary = NULL;
    json_member *secondary = NULL;
    keybinds_class classification;
    unsigned char *output = NULL;
    size_t output_length = 0;
    char reason[128];
    struct stat target_stat;
    mode_t target_mode;
    int index;
    int status = 1;
    bool target_exists;
    bool stale_route = false;
    bool swapped_route = false;
    bool mixed_route = false;

    memset(&default_document, 0, sizeof(default_document));
    memset(&target_document, 0, sizeof(target_document));
    default_document.fd = -1;
    target_document.fd = -1;
    for (index = 1; index < argc; ++index) {
        if (strcmp(argv[index], "--default") == 0 && index + 1 < argc) {
            default_path = argv[++index];
        } else if (strcmp(argv[index], "--target") == 0 && index + 1 < argc) {
            target_path = argv[++index];
        } else {
            usage(argv[0]);
            return 64;
        }
    }
    if (default_path == NULL || target_path == NULL) {
        usage(argv[0]);
        return 64;
    }
    reason[0] = '\0';
    if (!load_document(default_path, false, &default_document, reason,
                       sizeof(reason)) ||
        !validate_default_document(&default_document, &default_secondary,
                                   reason, sizeof(reason))) {
        fprintf(stderr, "keybinds=FAIL default=%s reason=%s\n", default_path,
                reason[0] == '\0' ? "invalid-default" : reason);
        goto cleanup;
    }
    target_exists = lstat(target_path, &target_stat) == 0;
    if (!target_exists && errno != ENOENT) {
        print_status("PRESERVED_UNSAFE", target_path, "cannot inspect target");
        status = 0;
        goto cleanup;
    }
    if (!target_exists) {
        if (!check_parent_directory(target_path, reason, sizeof(reason)) ||
            !atomic_write(target_path, default_document.data,
                          default_document.length,
                          default_document.stat.st_mode & 07777U, NULL, NULL, -1,
                          false, reason, sizeof(reason))) {
            fprintf(stderr, "keybinds=FAIL target=%s reason=%s\n", target_path,
                    reason);
            goto cleanup;
        }
        print_status("INSTALLED", target_path, NULL);
        status = 0;
        goto cleanup;
    }
    if (!S_ISREG(target_stat.st_mode)) {
        print_status("PRESERVED_UNSAFE", target_path, "target is not regular");
        status = 0;
        goto cleanup;
    }
    reason[0] = '\0';
    /* The swap repair must run at most once. The in-game KeyBinds UI
     * writes exactly the same X/R2 values a player deliberately chooses, so a
     * repeated repair silently reverts an authored mapping at every boot.
     * A marker next to the file records that the repair already happened. */
    char swap_marker[PATH_MAX];
    int swap_repair_done = 0;
    swap_marker[0] = '\0';
    {
        int written = snprintf(swap_marker, sizeof(swap_marker),
                               "%s.swap-repaired", target_path);
        if (written < 0 || (size_t)written >= sizeof(swap_marker)) {
            /* A truncated path would test and create the marker somewhere
             * else, silently re-running the repair on every boot. */
            swap_marker[0] = '\0';
            fprintf(stderr,
                    "keybinds=WARN target=%s reason=swap-marker-path-too-long\n",
                    target_path);
        }
    }
    if (swap_marker[0] != '\0')
        swap_repair_done = access(swap_marker, F_OK) == 0;
    if (!load_document(target_path, true, &target_document, reason,
                       sizeof(reason))) {
        print_status("PRESERVED_MALFORMED", target_path,
                     reason[0] == '\0' ? "invalid-input" : reason);
        status = 0;
        goto cleanup;
    }
    if (target_document.root.type != JSON_OBJECT) {
        print_status("PRESERVED_MALFORMED", target_path, "root is not object");
        status = 0;
        goto cleanup;
    }
    secondary = find_member(&target_document.root, "secondaryActionKeyBinds");
    if (secondary == NULL || secondary->value.type == JSON_NULL) {
        /* The established policy adds the packaged dictionary below. */
    } else if (secondary->value.type == JSON_OBJECT) {
        if (secondary->value.as.object->count != 0) {
            if (!classify_secondary(&secondary->value, &classification)) {
                print_status("PRESERVED_MALFORMED", target_path,
                             "unclassified-secondary");
                status = 0;
                goto cleanup;
            }
            if (classification == KEYBINDS_CURRENT) {
                unsigned char *completed = NULL;
                size_t completed_length = 0;
                size_t added = 0;
                bool completed_ok;

                if (!build_topup_output(target_document.data,
                                        target_document.length,
                                        &default_document,
                                        &default_secondary->value, &completed,
                                        &completed_length, &added, reason,
                                        sizeof(reason))) {
                    fprintf(stderr, "keybinds=FAIL target=%s reason=%s\n",
                            target_path, reason);
                    goto cleanup;
                }
                if (added == 0) {
                    print_status("CURRENT", target_path, NULL);
                    status = 0;
                    goto cleanup;
                }
                target_mode = target_document.stat.st_mode & 07777U;
                completed_ok = atomic_write(
                    target_path, completed, completed_length, target_mode,
                    &target_document.stat, &target_document.stat,
                    target_document.fd, true, reason, sizeof(reason));
                free(completed);
                if (!completed_ok) {
                    fprintf(stderr, "keybinds=FAIL target=%s reason=%s\n",
                            target_path, reason);
                    goto cleanup;
                }
                print_status("COMPLETED", target_path, NULL);
                status = 0;
                goto cleanup;
            }
            if (classification == KEYBINDS_CUSTOM) {
                print_status("PRESERVED_CUSTOM", target_path, NULL);
                status = 0;
                goto cleanup;
            }
            if (classification == KEYBINDS_SWAPPED) {
                if (swap_repair_done) {
                    print_status("PRESERVED_CUSTOM", target_path,
                                 "swap repair already applied");
                    status = 0;
                    goto cleanup;
                }
                swapped_route = true;
            }
            else if (classification == KEYBINDS_MIXED)
                mixed_route = true;
            else
                stale_route = true;
        }
    } else {
        print_status("PRESERVED_MALFORMED", target_path,
                     "secondaryActionKeyBinds is not object or null");
        status = 0;
        goto cleanup;
    }
    reason[0] = '\0';
    if (swapped_route) {
        if (!build_swapped_output(&target_document, &secondary->value, &output,
                                  &output_length, reason, sizeof(reason))) {
            fprintf(stderr, "keybinds=FAIL target=%s reason=%s\n", target_path,
                    reason);
            goto cleanup;
        }
    } else if (mixed_route) {
        if (!build_mixed_output(&target_document, &secondary->value, &output,
                                &output_length, reason, sizeof(reason))) {
            fprintf(stderr, "keybinds=FAIL target=%s reason=%s\n", target_path,
                    reason);
            goto cleanup;
        }
    } else if (stale_route) {
        if (!build_stale_output(&target_document, &secondary->value, &output,
                                &output_length, reason, sizeof(reason))) {
            fprintf(stderr, "keybinds=FAIL target=%s reason=%s\n", target_path,
                reason);
            goto cleanup;
        }
    } else if (!build_defaulted_output(
                   &target_document, secondary, &default_document,
                   default_secondary, &output, &output_length, reason,
                   sizeof(reason))) {
        fprintf(stderr, "keybinds=FAIL target=%s reason=%s\n", target_path,
                reason);
        goto cleanup;
    }
    /* Migration routes rewrite a few keys and leave the rest alone, so an old
     * card can still lack later combinations afterwards. */
    if (swapped_route || mixed_route || stale_route) {
        unsigned char *completed = NULL;
        size_t completed_length = 0;
        size_t added = 0;

        if (!build_topup_output(output, output_length, &default_document,
                                &default_secondary->value, &completed,
                                &completed_length, &added, reason,
                                sizeof(reason))) {
            fprintf(stderr, "keybinds=FAIL target=%s reason=%s\n", target_path,
                    reason);
            goto cleanup;
        }
        if (added != 0) {
            free(output);
            output = completed;
            output_length = completed_length;
        }
    }
    target_mode = target_document.stat.st_mode & 07777U;
    if (!atomic_write(target_path, output, output_length, target_mode,
                      &target_document.stat, &target_document.stat,
                      target_document.fd, true, reason, sizeof(reason))) {
        fprintf(stderr, "keybinds=FAIL target=%s reason=%s\n", target_path,
                reason);
        goto cleanup;
    }
    if (swapped_route && swap_marker[0] != '\0') {
        int marker_fd = open(swap_marker,
                             O_WRONLY | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0600);
        if (marker_fd >= 0) {
            (void)close(marker_fd);
        } else {
            /* Without the marker the next launch repairs again; say so instead
             * of reverting an authored mapping invisibly. */
            fprintf(stderr,
                    "keybinds=WARN target=%s reason=swap-marker-write-failed errno=%d\n",
                    target_path, errno);
        }
    }
    if (secondary != NULL && secondary->value.type == JSON_OBJECT &&
        secondary->value.as.object->count != 0) {
        print_status("MIGRATED", target_path, NULL);
    } else {
        print_status("DEFAULTS_ADDED", target_path, NULL);
    }
    status = 0;

cleanup:
    free(output);
    loaded_document_free(&target_document);
    loaded_document_free(&default_document);
    return status;
}
