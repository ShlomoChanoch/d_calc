#include <ctype.h>
#include <errno.h>
#include <locale.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bia_errors.h"
#include "bia_io.h"
#include "bia_scenario.h"

#define BIA_MAX_LINE 4096
#define BIA_MAX_FIELD 1024
#define BIA_MAX_FILE (8u * 1024u * 1024u)

typedef struct {
    char *description;
    bia_impact_type_t type;
    double unit_rate;
    double multiplier;
} bia_raw_item_t;

typedef struct {
    const char *p;
} bia_json_t;

typedef struct {
    char value[64];
    int active;
} bia_locale_guard_t;

/* ---------- utilitarios ---------- */

static char *bia_dup_string(const char *text)
{
    size_t length = strlen(text) + 1u;
    char *copy = malloc(length);
    if (copy) {
        memcpy(copy, text, length);
    }
    return copy;
}

static void bia_copy_string(char *destination, size_t capacity,
                            const char *source)
{
    size_t i = 0;
    while (source[i] != '\0' && i + 1u < capacity) {
        destination[i] = source[i];
        ++i;
    }
    destination[i] = '\0';
}

static int bia_ends_with_json(const char *path)
{
    const char *dot = strrchr(path, '.');
    const char *slash = strrchr(path, '/');

    if (!dot || (slash && dot < slash)) {
        return 0;
    }
    ++dot;
    return dot[0] != '\0' &&
           tolower((unsigned char)dot[0]) == 'j' &&
           tolower((unsigned char)dot[1]) == 's' &&
           tolower((unsigned char)dot[2]) == 'o' &&
           tolower((unsigned char)dot[3]) == 'n' &&
           dot[4] == '\0';
}

static void bia_locale_guard_enter(bia_locale_guard_t *guard)
{
    const char *current = setlocale(LC_NUMERIC, NULL);

    guard->active = 0;
    if (current) {
        size_t length = strlen(current);
        if (length >= sizeof(guard->value)) {
            length = sizeof(guard->value) - 1u;
        }
        memcpy(guard->value, current, length);
        guard->value[length] = '\0';
        guard->active = 1;
    }
    (void)setlocale(LC_NUMERIC, "C");
}

static void bia_locale_guard_leave(bia_locale_guard_t *guard)
{
    if (guard->active) {
        (void)setlocale(LC_NUMERIC, guard->value);
        guard->active = 0;
    }
}

static bia_status_t bia_read_file(const char *path, char **out_buffer)
{
    bia_status_t status = BIA_OK;
    FILE *fp = NULL;
    char *buffer = NULL;
    long length = 0;
    size_t bytes_read = 0;

    if (!path || !out_buffer) {
        return BIA_ERR_NULL_POINTER;
    }

    fp = fopen(path, "rb");
    if (!fp) {
        return BIA_ERR_IO_FAILURE;
    }
    if (fseek(fp, 0, SEEK_END) != 0) {
        status = BIA_ERR_IO_FAILURE;
        goto cleanup;
    }
    length = ftell(fp);
    if (length < 0 || (unsigned long)length > BIA_MAX_FILE) {
        status = BIA_ERR_IO_FAILURE;
        goto cleanup;
    }
    rewind(fp);

    buffer = malloc((size_t)length + 1u);
    if (!buffer) {
        status = BIA_ERR_OUT_OF_MEMORY;
        goto cleanup;
    }
    bytes_read = fread(buffer, 1, (size_t)length, fp);
    if (bytes_read != (size_t)length || ferror(fp)) {
        status = BIA_ERR_IO_FAILURE;
        goto cleanup;
    }
    buffer[bytes_read] = '\0';

    *out_buffer = buffer;
    buffer = NULL;

cleanup:
    free(buffer);
    (void)fclose(fp);
    return status;
}

static int bia_parse_double(const char *text, double *out_value)
{
    char *end = NULL;
    double value = 0.0;

    while (isspace((unsigned char)*text)) {
        ++text;
    }
    errno = 0;
    value = strtod(text, &end);
    if (end == text || errno == ERANGE || !isfinite(value)) {
        return 0;
    }
    while (isspace((unsigned char)*end)) {
        ++end;
    }
    if (*end != '\0') {
        return 0;
    }
    *out_value = value;
    return 1;
}

static int bia_type_from_string(const char *text, bia_impact_type_t *out_type)
{
    if (!strcmp(text, "RTO_LINEAR") ||
        !strcmp(text, "BIA_IMPACT_RTO_LINEAR")) {
        *out_type = BIA_IMPACT_RTO_LINEAR;
    } else if (!strcmp(text, "RPO_LINEAR") ||
               !strcmp(text, "BIA_IMPACT_RPO_LINEAR")) {
        *out_type = BIA_IMPACT_RPO_LINEAR;
    } else if (!strcmp(text, "SLA_TRIGGER") ||
               !strcmp(text, "BIA_IMPACT_SLA_TRIGGER")) {
        *out_type = BIA_IMPACT_SLA_TRIGGER;
    } else if (!strcmp(text, "FIXED_RECOVERY") ||
               !strcmp(text, "BIA_IMPACT_FIXED_RECOVERY")) {
        *out_type = BIA_IMPACT_FIXED_RECOVERY;
    } else {
        return 0;
    }
    return 1;
}

static const char *bia_type_to_string(bia_impact_type_t type)
{
    switch (type) {
    case BIA_IMPACT_RTO_LINEAR:
        return "RTO_LINEAR";
    case BIA_IMPACT_RPO_LINEAR:
        return "RPO_LINEAR";
    case BIA_IMPACT_SLA_TRIGGER:
        return "SLA_TRIGGER";
    case BIA_IMPACT_FIXED_RECOVERY:
        return "FIXED_RECOVERY";
    default:
        return "UNKNOWN";
    }
}

static int bia_is_blank(const char *text)
{
    while (*text) {
        if (!isspace((unsigned char)*text)) {
            return 0;
        }
        ++text;
    }
    return 1;
}

/* ---------- CSV ---------- */

static int bia_csv_read_line(const char **cursor, char *line, size_t capacity)
{
    const char *p = *cursor;
    size_t i = 0;

    if (*p == '\0') {
        return 0;
    }
    while (*p != '\0' && *p != '\n') {
        if (i + 1u >= capacity) {
            return -1;
        }
        line[i++] = *p++;
    }
    if (*p == '\n') {
        ++p;
    }
    line[i] = '\0';
    *cursor = p;

    i = strlen(line);
    if (i > 0 && line[i - 1u] == '\r') {
        line[i - 1u] = '\0';
    }
    return 1;
}

static int bia_csv_next_field(const char **cursor, char *out,
                              size_t capacity, int expect_comma)
{
    const char *p = *cursor;
    size_t i = 0;

    if (*p == '"') {
        int closed = 0;

        ++p;
        while (*p != '\0') {
            if (*p == '"') {
                if (p[1] == '"') {
                    if (i + 1u >= capacity) {
                        return 0;
                    }
                    out[i++] = '"';
                    p += 2;
                    continue;
                }
                ++p;
                closed = 1;
                break;
            }
            if (i + 1u >= capacity) {
                return 0;
            }
            out[i++] = *p++;
        }
        if (!closed) {
            return 0;
        }
    } else {
        while (*p != '\0' && *p != ',') {
            if (i + 1u >= capacity) {
                return 0;
            }
            out[i++] = *p++;
        }
    }

    if (expect_comma) {
        if (*p != ',') {
            return 0;
        }
        ++p;
    } else if (*p != '\0') {
        return 0;
    }

    out[i] = '\0';
    *cursor = p;
    return 1;
}

static int bia_csv_read_row(const char **cursor,
                            char fields[][BIA_MAX_FIELD],
                            size_t expected)
{
    char line[BIA_MAX_LINE];
    const char *p = line;
    size_t i;

    if (bia_csv_read_line(cursor, line, sizeof(line)) != 1) {
        return 0;
    }
    for (i = 0; i < expected; ++i) {
        if (!bia_csv_next_field(&p, fields[i], BIA_MAX_FIELD,
                                i + 1u < expected)) {
            return 0;
        }
    }
    return 1;
}

static bia_status_t bia_import_csv(const char *text, bia_scenario_t **out_scenario)
{
    bia_status_t status = BIA_OK;
    bia_scenario_t *scenario = NULL;
    char values[6][BIA_MAX_FIELD];
    char name[BIA_MAX_FIELD];
    bia_params_t params;
    const char *cursor = text;
    char line[BIA_MAX_LINE];

    if (!bia_csv_read_row(&cursor, values, 6)) {
        return BIA_ERR_PARSE_FAILURE;
    }
    if (!strcmp(values[0], "name")) {
        if (!bia_csv_read_row(&cursor, values, 6)) {
            return BIA_ERR_PARSE_FAILURE;
        }
    }

    bia_copy_string(name, sizeof(name), values[0]);
    if (!bia_parse_double(values[1], &params.rto_hours) ||
        !bia_parse_double(values[2], &params.rpo_hours) ||
        !bia_parse_double(values[3], &params.aro_rate) ||
        !bia_parse_double(values[4], &params.sla_trigger_hours) ||
        !bia_parse_double(values[5], &params.dr_annual_cost)) {
        return BIA_ERR_PARSE_FAILURE;
    }

    status = bia_scenario_create(name, &scenario);
    if (status != BIA_OK) {
        return status;
    }
    status = bia_scenario_set_params(scenario, &params);
    if (status != BIA_OK) {
        status = BIA_ERR_PARSE_FAILURE;
        goto cleanup;
    }

    for (;;) {
        int line_status = bia_csv_read_line(&cursor, line, sizeof(line));
        char item_fields[4][BIA_MAX_FIELD];
        const char *p = line;
        bia_impact_type_t type = BIA_IMPACT_RTO_LINEAR;
        double unit_rate = 0.0;
        double multiplier = 0.0;

        if (line_status == 0) {
            break;
        }
        if (line_status < 0) {
            status = BIA_ERR_PARSE_FAILURE;
            goto cleanup;
        }

        if (bia_is_blank(line) || line[0] == '#') {
            continue;
        }
        if (!bia_csv_next_field(&p, item_fields[0], BIA_MAX_FIELD, 1) ||
            !bia_csv_next_field(&p, item_fields[1], BIA_MAX_FIELD, 1) ||
            !bia_csv_next_field(&p, item_fields[2], BIA_MAX_FIELD, 1) ||
            !bia_csv_next_field(&p, item_fields[3], BIA_MAX_FIELD, 0)) {
            status = BIA_ERR_PARSE_FAILURE;
            goto cleanup;
        }
        if (!strcmp(item_fields[0], "description")) {
            continue;
        }
        if (!bia_type_from_string(item_fields[1], &type) ||
            !bia_parse_double(item_fields[2], &unit_rate) ||
            !bia_parse_double(item_fields[3], &multiplier)) {
            status = BIA_ERR_PARSE_FAILURE;
            goto cleanup;
        }

        status = bia_scenario_add_item(scenario, item_fields[0], type,
                                       unit_rate, multiplier);
        if (status != BIA_OK) {
            if (status != BIA_ERR_OUT_OF_MEMORY) {
                status = BIA_ERR_PARSE_FAILURE;
            }
            goto cleanup;
        }
    }

    *out_scenario = scenario;
    scenario = NULL;

cleanup:
    bia_scenario_destroy(&scenario);
    return status;
}

/* ---------- JSON ---------- */

static void bia_json_skip_space(bia_json_t *json)
{
    while (isspace((unsigned char)*json->p)) {
        ++json->p;
    }
}

static int bia_json_expect(bia_json_t *json, char expected)
{
    bia_json_skip_space(json);
    if (*json->p != expected) {
        return 0;
    }
    ++json->p;
    return 1;
}

static int bia_hex_value(char ch)
{
    if (ch >= '0' && ch <= '9') {
        return ch - '0';
    }
    if (ch >= 'a' && ch <= 'f') {
        return 10 + (ch - 'a');
    }
    if (ch >= 'A' && ch <= 'F') {
        return 10 + (ch - 'A');
    }
    return -1;
}

static int bia_json_string(bia_json_t *json, char *out, size_t capacity)
{
    size_t i = 0;

    bia_json_skip_space(json);
    if (*json->p != '"') {
        return 0;
    }
    ++json->p;

    while (*json->p != '\0') {
        unsigned char c = (unsigned char)*json->p++;

        if (c == '"') {
            out[i] = '\0';
            return 1;
        }
        if (c == '\\') {
            if (*json->p == '\0') {
                return 0;
            }
            if (*json->p == 'u') {
                unsigned int cp = 0;
                int k;

                ++json->p;
                for (k = 0; k < 4; ++k) {
                    int digit = bia_hex_value(json->p[k]);
                    if (digit < 0) {
                        return 0;
                    }
                    cp = (cp << 4) | (unsigned int)digit;
                }
                json->p += 4;
                if (cp == 0u || (cp >= 0xD800u && cp <= 0xDFFFu)) {
                    return 0;
                }
                if (cp < 0x80u) {
                    if (i + 1u >= capacity) return 0;
                    out[i++] = (char)cp;
                } else if (cp < 0x800u) {
                    if (i + 2u >= capacity) return 0;
                    out[i++] = (char)(0xC0u | (cp >> 6));
                    out[i++] = (char)(0x80u | (cp & 0x3Fu));
                } else {
                    if (i + 3u >= capacity) return 0;
                    out[i++] = (char)(0xE0u | (cp >> 12));
                    out[i++] = (char)(0x80u | ((cp >> 6) & 0x3Fu));
                    out[i++] = (char)(0x80u | (cp & 0x3Fu));
                }
                continue;
            }
            switch (*json->p) {
            case '"': c = '"'; break;
            case '\\': c = '\\'; break;
            case '/': c = '/'; break;
            case 'n': c = '\n'; break;
            case 'r': c = '\r'; break;
            case 't': c = '\t'; break;
            case 'b': c = '\b'; break;
            case 'f': c = '\f'; break;
            default: return 0;
            }
            ++json->p;
        }
        if (i + 1u >= capacity) {
            return 0;
        }
        out[i++] = (char)c;
    }
    return 0;
}

static int bia_json_number(bia_json_t *json, double *out_value)
{
    char *end = NULL;
    double value = 0.0;

    bia_json_skip_space(json);
    errno = 0;
    value = strtod(json->p, &end);
    if (end == json->p || errno == ERANGE || !isfinite(value)) {
        return 0;
    }
    json->p = end;
    *out_value = value;
    return 1;
}

static int bia_json_skip_value(bia_json_t *json, int depth)
{
    char ignored[BIA_MAX_FIELD];
    double ignored_number = 0.0;

    if (depth > 16) {
        return 0;
    }
    bia_json_skip_space(json);

    if (*json->p == '"') {
        return bia_json_string(json, ignored, sizeof(ignored));
    }
    if (*json->p == '{') {
        ++json->p;
        bia_json_skip_space(json);
        if (*json->p == '}') {
            ++json->p;
            return 1;
        }
        for (;;) {
            if (!bia_json_string(json, ignored, sizeof(ignored)) ||
                !bia_json_expect(json, ':') ||
                !bia_json_skip_value(json, depth + 1)) {
                return 0;
            }
            bia_json_skip_space(json);
            if (*json->p == '}') {
                ++json->p;
                return 1;
            }
            if (!bia_json_expect(json, ',')) {
                return 0;
            }
        }
    }
    if (*json->p == '[') {
        ++json->p;
        bia_json_skip_space(json);
        if (*json->p == ']') {
            ++json->p;
            return 1;
        }
        for (;;) {
            if (!bia_json_skip_value(json, depth + 1)) {
                return 0;
            }
            bia_json_skip_space(json);
            if (*json->p == ']') {
                ++json->p;
                return 1;
            }
            if (!bia_json_expect(json, ',')) {
                return 0;
            }
        }
    }
    if (!strncmp(json->p, "true", 4)) {
        json->p += 4;
        return 1;
    }
    if (!strncmp(json->p, "false", 5)) {
        json->p += 5;
        return 1;
    }
    if (!strncmp(json->p, "null", 4)) {
        json->p += 4;
        return 1;
    }
    return bia_json_number(json, &ignored_number);
}

static void bia_raw_items_free(bia_raw_item_t *items, size_t count)
{
    size_t i;
    for (i = 0; i < count; ++i) {
        free(items[i].description);
    }
    free(items);
}

static bia_status_t bia_raw_item_append(bia_raw_item_t **items,
                                        size_t *count,
                                        size_t *capacity,
                                        const char *description,
                                        bia_impact_type_t type,
                                        double unit_rate,
                                        double multiplier)
{
    bia_raw_item_t *temporary = NULL;
    char *description_copy = NULL;
    size_t new_capacity;

    if (*count == *capacity) {
        new_capacity = *capacity ? *capacity * 2u : 4u;
        if (new_capacity < *capacity ||
            new_capacity > (size_t)-1 / sizeof(**items)) {
            return BIA_ERR_OUT_OF_MEMORY;
        }
        temporary = realloc(*items, new_capacity * sizeof(**items));
        if (!temporary) {
            return BIA_ERR_OUT_OF_MEMORY;
        }
        *items = temporary;
        *capacity = new_capacity;
    }

    description_copy = bia_dup_string(description);
    if (!description_copy) {
        return BIA_ERR_OUT_OF_MEMORY;
    }
    (*items)[*count].description = description_copy;
    (*items)[*count].type = type;
    (*items)[*count].unit_rate = unit_rate;
    (*items)[*count].multiplier = multiplier;
    ++*count;
    return BIA_OK;
}

static int bia_json_parse_params(bia_json_t *json, bia_params_t *params)
{
    char key[BIA_MAX_FIELD];
    int fields = 0;

    if (!bia_json_expect(json, '{')) {
        return 0;
    }
    bia_json_skip_space(json);
    if (*json->p == '}') {
        ++json->p;
        return 0;
    }

    for (;;) {
        if (!bia_json_string(json, key, sizeof(key)) ||
            !bia_json_expect(json, ':')) {
            return 0;
        }
        if (!strcmp(key, "rto_hours")) {
            if (!bia_json_number(json, &params->rto_hours)) return 0;
            fields |= 1;
        } else if (!strcmp(key, "rpo_hours")) {
            if (!bia_json_number(json, &params->rpo_hours)) return 0;
            fields |= 2;
        } else if (!strcmp(key, "aro_rate")) {
            if (!bia_json_number(json, &params->aro_rate)) return 0;
            fields |= 4;
        } else if (!strcmp(key, "sla_trigger_hours")) {
            if (!bia_json_number(json, &params->sla_trigger_hours)) return 0;
            fields |= 8;
        } else if (!strcmp(key, "dr_annual_cost")) {
            if (!bia_json_number(json, &params->dr_annual_cost)) return 0;
            fields |= 16;
        } else if (!bia_json_skip_value(json, 0)) {
            return 0;
        }

        bia_json_skip_space(json);
        if (*json->p == '}') {
            ++json->p;
            break;
        }
        if (!bia_json_expect(json, ',')) {
            return 0;
        }
    }
    return fields == 31;
}

static bia_status_t bia_json_parse_items(bia_json_t *json,
                                         bia_raw_item_t **items,
                                         size_t *count,
                                         size_t *capacity)
{
    char key[BIA_MAX_FIELD];
    char description[BIA_MAX_FIELD];
    char type_name[BIA_MAX_FIELD];
    bia_impact_type_t type = BIA_IMPACT_RTO_LINEAR;
    double unit_rate = 0.0;
    double multiplier = 0.0;
    int have_description = 0;
    int have_type = 0;
    int have_rate = 0;
    int have_multiplier = 0;

    if (!bia_json_expect(json, '[')) {
        return BIA_ERR_PARSE_FAILURE;
    }
    bia_json_skip_space(json);
    if (*json->p == ']') {
        ++json->p;
        return BIA_OK;
    }

    for (;;) {
        bia_status_t append_status;

        have_description = 0;
        have_type = 0;
        have_rate = 0;
        have_multiplier = 0;
        description[0] = '\0';
        type_name[0] = '\0';

        if (!bia_json_expect(json, '{')) {
            return BIA_ERR_PARSE_FAILURE;
        }
        for (;;) {
            if (!bia_json_string(json, key, sizeof(key)) ||
                !bia_json_expect(json, ':')) {
                return BIA_ERR_PARSE_FAILURE;
            }
            if (!strcmp(key, "description")) {
                if (!bia_json_string(json, description, sizeof(description))) {
                    return BIA_ERR_PARSE_FAILURE;
                }
                have_description = 1;
            } else if (!strcmp(key, "type")) {
                if (!bia_json_string(json, type_name, sizeof(type_name))) {
                    return BIA_ERR_PARSE_FAILURE;
                }
                have_type = 1;
            } else if (!strcmp(key, "unit_rate")) {
                if (!bia_json_number(json, &unit_rate)) {
                    return BIA_ERR_PARSE_FAILURE;
                }
                have_rate = 1;
            } else if (!strcmp(key, "multiplier")) {
                if (!bia_json_number(json, &multiplier)) {
                    return BIA_ERR_PARSE_FAILURE;
                }
                have_multiplier = 1;
            } else if (!bia_json_skip_value(json, 0)) {
                return BIA_ERR_PARSE_FAILURE;
            }

            bia_json_skip_space(json);
            if (*json->p == '}') {
                ++json->p;
                break;
            }
            if (!bia_json_expect(json, ',')) {
                return BIA_ERR_PARSE_FAILURE;
            }
        }

        if (!have_description || !have_type || !have_rate || !have_multiplier ||
            !bia_type_from_string(type_name, &type)) {
            return BIA_ERR_PARSE_FAILURE;
        }
        append_status = bia_raw_item_append(items, count, capacity, description,
                                            type, unit_rate, multiplier);
        if (append_status != BIA_OK) {
            return append_status;
        }

        bia_json_skip_space(json);
        if (*json->p == ']') {
            ++json->p;
            return BIA_OK;
        }
        if (!bia_json_expect(json, ',')) {
            return BIA_ERR_PARSE_FAILURE;
        }
    }
}

static bia_status_t bia_import_json(const char *text, bia_scenario_t **out_scenario)
{
    bia_status_t status = BIA_OK;
    bia_json_t json;
    char key[BIA_MAX_FIELD];
    char name[BIA_MAX_FIELD] = "";
    bia_params_t params;
    bia_raw_item_t *raw_items = NULL;
    size_t raw_count = 0;
    size_t raw_capacity = 0;
    bia_scenario_t *scenario = NULL;
    int have_name = 0;
    int have_params = 0;
    int have_items = 0;
    size_t i;

    json.p = text;
    memset(&params, 0, sizeof(params));

    if (!bia_json_expect(&json, '{')) {
        return BIA_ERR_PARSE_FAILURE;
    }
    for (;;) {
        bia_json_skip_space(&json);
        if (*json.p == '}') {
            ++json.p;
            break;
        }
        if (!bia_json_string(&json, key, sizeof(key)) ||
            !bia_json_expect(&json, ':')) {
            status = BIA_ERR_PARSE_FAILURE;
            goto cleanup;
        }
        if (!strcmp(key, "name")) {
            if (!bia_json_string(&json, name, sizeof(name))) {
                status = BIA_ERR_PARSE_FAILURE;
                goto cleanup;
            }
            have_name = 1;
        } else if (!strcmp(key, "params")) {
            if (!bia_json_parse_params(&json, &params)) {
                status = BIA_ERR_PARSE_FAILURE;
                goto cleanup;
            }
            have_params = 1;
        } else if (!strcmp(key, "items")) {
            status = bia_json_parse_items(&json, &raw_items, &raw_count, &raw_capacity);
            if (status != BIA_OK) {
                goto cleanup;
            }
            have_items = 1;
        } else if (!bia_json_skip_value(&json, 0)) {
            status = BIA_ERR_PARSE_FAILURE;
            goto cleanup;
        }

        bia_json_skip_space(&json);
        if (*json.p == '}') {
            ++json.p;
            break;
        }
        if (!bia_json_expect(&json, ',')) {
            status = BIA_ERR_PARSE_FAILURE;
            goto cleanup;
        }
    }
    bia_json_skip_space(&json);
    if (*json.p != '\0' || !have_name || !have_params || !have_items) {
        status = BIA_ERR_PARSE_FAILURE;
        goto cleanup;
    }

    status = bia_scenario_create(name, &scenario);
    if (status != BIA_OK) {
        goto cleanup;
    }
    status = bia_scenario_set_params(scenario, &params);
    if (status != BIA_OK) {
        status = BIA_ERR_PARSE_FAILURE;
        goto cleanup;
    }
    for (i = 0; i < raw_count; ++i) {
        status = bia_scenario_add_item(scenario, raw_items[i].description,
                                       raw_items[i].type,
                                       raw_items[i].unit_rate,
                                       raw_items[i].multiplier);
        if (status != BIA_OK) {
            if (status != BIA_ERR_OUT_OF_MEMORY) {
                status = BIA_ERR_PARSE_FAILURE;
            }
            goto cleanup;
        }
    }

    *out_scenario = scenario;
    scenario = NULL;

cleanup:
    bia_scenario_destroy(&scenario);
    bia_raw_items_free(raw_items, raw_count);
    return status;
}

/* ---------- API publica ---------- */

bia_status_t bia_io_import_scenario(const char *path, bia_scenario_t **out_scenario)
{
    bia_status_t status = BIA_OK;
    bia_locale_guard_t guard;
    char *buffer = NULL;

    if (!path || !out_scenario) {
        return BIA_ERR_NULL_POINTER;
    }

    status = bia_read_file(path, &buffer);
    if (status != BIA_OK) {
        return status;
    }

    guard.active = 0;
    bia_locale_guard_enter(&guard);
    status = bia_ends_with_json(path) ? bia_import_json(buffer, out_scenario)
                                      : bia_import_csv(buffer, out_scenario);
    bia_locale_guard_leave(&guard);

    free(buffer);
    return status;
}

static int bia_write_csv_string(FILE *fp, const char *value)
{
    const unsigned char *p = (const unsigned char *)value;

    if (fputc('"', fp) == EOF) {
        return 0;
    }
    while (*p != '\0') {
        if (*p == '"') {
            if (fputc('"', fp) == EOF) {
                return 0;
            }
        }
        if (fputc(*p++, fp) == EOF) {
            return 0;
        }
    }
    return fputc('"', fp) != EOF;
}

#define BIA_WRITE(...)                                            \
    do {                                                          \
        if (fprintf(fp, __VA_ARGS__) < 0) {                        \
            status = BIA_ERR_IO_FAILURE;                          \
            goto cleanup;                                         \
        }                                                         \
    } while (0)

bia_status_t bia_io_export_csv(const char *path,
                               const bia_scenario_t *scenario,
                               const bia_result_t *result)
{
    bia_status_t status = BIA_OK;
    bia_locale_guard_t guard;
    FILE *fp = NULL;
    const char *name = NULL;
    bia_params_t params;
    size_t count = 0;
    size_t i;

    if (!path || !scenario || !result) {
        return BIA_ERR_NULL_POINTER;
    }
    status = bia_scenario_name(scenario, &name);
    if (status != BIA_OK) {
        return status;
    }
    status = bia_scenario_params(scenario, &params);
    if (status != BIA_OK) {
        return status;
    }
    status = bia_scenario_item_count(scenario, &count);
    if (status != BIA_OK) {
        return status;
    }

    fp = fopen(path, "wb");
    if (!fp) {
        return BIA_ERR_IO_FAILURE;
    }

    guard.active = 0;
    bia_locale_guard_enter(&guard);

    if (!bia_write_csv_string(fp, name)) {
        status = BIA_ERR_IO_FAILURE;
        goto cleanup;
    }
    BIA_WRITE(",%.17g,%.17g,%.17g,%.17g,%.17g\n",
              params.rto_hours, params.rpo_hours, params.aro_rate,
              params.sla_trigger_hours, params.dr_annual_cost);
    BIA_WRITE("description,type,unit_rate,multiplier\n");

    for (i = 0; i < count; ++i) {
        const char *description = NULL;
        bia_impact_type_t type = BIA_IMPACT_RTO_LINEAR;
        double unit_rate = 0.0;
        double multiplier = 0.0;

        status = bia_scenario_item_at(scenario, i, &description, &type,
                                      &unit_rate, &multiplier);
        if (status != BIA_OK) {
            goto cleanup;
        }
        if (!bia_write_csv_string(fp, description)) {
            status = BIA_ERR_IO_FAILURE;
            goto cleanup;
        }
        BIA_WRITE(",%s,%.17g,%.17g\n", bia_type_to_string(type),
                  unit_rate, multiplier);
    }

    BIA_WRITE("# result,sle=%.17g,ale=%.17g,balance=%.17g,roi=%.17g,status=%s\n",
              result->sle, result->ale, result->annual_balance,
              result->roi_percent,
              result->viability == BIA_STATUS_VIABLE ? "VIAVEL" : "REVISAR");

cleanup:
    bia_locale_guard_leave(&guard);
    if (fclose(fp) != 0 && status == BIA_OK) {
        status = BIA_ERR_IO_FAILURE;
    }
    return status;
}

static int bia_write_json_string(FILE *fp, const char *value)
{
    const unsigned char *p = (const unsigned char *)value;

    if (fputc('"', fp) == EOF) {
        return 0;
    }
    while (*p != '\0') {
        switch (*p) {
        case '"':
            if (fputs("\\\"", fp) == EOF) return 0;
            break;
        case '\\':
            if (fputs("\\\\", fp) == EOF) return 0;
            break;
        case '\n':
            if (fputs("\\n", fp) == EOF) return 0;
            break;
        case '\r':
            if (fputs("\\r", fp) == EOF) return 0;
            break;
        case '\t':
            if (fputs("\\t", fp) == EOF) return 0;
            break;
        default:
            if (*p < 0x20u) {
                if (fprintf(fp, "\\u%04x", (unsigned)*p) < 0) return 0;
            } else if (fputc(*p, fp) == EOF) {
                return 0;
            }
            break;
        }
        ++p;
    }
    return fputc('"', fp) != EOF;
}

bia_status_t bia_io_export_json(const char *path,
                                const bia_scenario_t *scenario,
                                const bia_result_t *result)
{
    bia_status_t status = BIA_OK;
    bia_locale_guard_t guard;
    FILE *fp = NULL;
    const char *name = NULL;
    bia_params_t params;
    size_t count = 0;
    size_t i;

    if (!path || !scenario || !result) {
        return BIA_ERR_NULL_POINTER;
    }
    status = bia_scenario_name(scenario, &name);
    if (status != BIA_OK) {
        return status;
    }
    status = bia_scenario_params(scenario, &params);
    if (status != BIA_OK) {
        return status;
    }
    status = bia_scenario_item_count(scenario, &count);
    if (status != BIA_OK) {
        return status;
    }

    fp = fopen(path, "wb");
    if (!fp) {
        return BIA_ERR_IO_FAILURE;
    }

    guard.active = 0;
    bia_locale_guard_enter(&guard);

    BIA_WRITE("{\n  \"name\": ");
    if (!bia_write_json_string(fp, name)) {
        status = BIA_ERR_IO_FAILURE;
        goto cleanup;
    }
    BIA_WRITE(",\n  \"params\": {\n"
              "    \"rto_hours\": %.17g,\n"
              "    \"rpo_hours\": %.17g,\n"
              "    \"aro_rate\": %.17g,\n"
              "    \"sla_trigger_hours\": %.17g,\n"
              "    \"dr_annual_cost\": %.17g\n"
              "  },\n  \"items\": [\n",
              params.rto_hours, params.rpo_hours, params.aro_rate,
              params.sla_trigger_hours, params.dr_annual_cost);

    for (i = 0; i < count; ++i) {
        const char *description = NULL;
        bia_impact_type_t type = BIA_IMPACT_RTO_LINEAR;
        double unit_rate = 0.0;
        double multiplier = 0.0;

        status = bia_scenario_item_at(scenario, i, &description, &type,
                                      &unit_rate, &multiplier);
        if (status != BIA_OK) {
            goto cleanup;
        }
        BIA_WRITE("    { \"description\": ");
        if (!bia_write_json_string(fp, description)) {
            status = BIA_ERR_IO_FAILURE;
            goto cleanup;
        }
        BIA_WRITE(", \"type\": \"%s\", \"unit_rate\": %.17g, "
                  "\"multiplier\": %.17g }%s\n",
                  bia_type_to_string(type), unit_rate, multiplier,
                  i + 1u < count ? "," : "");
    }

    BIA_WRITE("  ],\n  \"result\": {\n"
              "    \"sle\": %.17g,\n"
              "    \"ale\": %.17g,\n"
              "    \"annual_balance\": %.17g,\n"
              "    \"roi_percent\": %.17g,\n"
              "    \"viability\": \"%s\"\n"
              "  }\n}\n",
              result->sle, result->ale, result->annual_balance,
              result->roi_percent,
              result->viability == BIA_STATUS_VIABLE ? "VIAVEL" : "REVISAR");

cleanup:
    bia_locale_guard_leave(&guard);
    if (fclose(fp) != 0 && status == BIA_OK) {
        status = BIA_ERR_IO_FAILURE;
    }
    return status;
}

#undef BIA_WRITE
