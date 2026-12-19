#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "bia_errors.h"
#include "bia_scenario.h"

typedef struct {
    char *description;
    bia_impact_type_t type;
    double unit_rate;
    double multiplier;
} bia_item_t;

struct bia_scenario {
    char *name;
    bia_params_t params;
    bia_item_t *items;
    size_t count;
    size_t capacity;
};

/* strdup e POSIX, nao C11 pedantico: helper interno de 5 linhas. */
static char *bia_strdup(const char *s)
{
    size_t n = strlen(s) + 1;
    char *copy = malloc(n);
    if (copy) {
        memcpy(copy, s, n);
    }
    return copy;
}

static int bia_value_is_valid(double value)
{
    return isfinite(value) && value >= 0.0;
}

static int bia_params_are_valid(const bia_params_t *params)
{
    return bia_value_is_valid(params->rto_hours) &&
           bia_value_is_valid(params->rpo_hours) &&
           bia_value_is_valid(params->aro_rate) &&
           bia_value_is_valid(params->sla_trigger_hours) &&
           bia_value_is_valid(params->dr_annual_cost);
}

bia_status_t bia_scenario_create(const char *name, bia_scenario_t **out_scenario)
{
    bia_status_t status = BIA_OK;
    bia_scenario_t *scenario = NULL;

    if (!name || !out_scenario) {
        return BIA_ERR_NULL_POINTER;
    }

    scenario = calloc(1, sizeof(*scenario));
    if (!scenario) {
        return BIA_ERR_OUT_OF_MEMORY;
    }

    scenario->name = bia_strdup(name);
    if (!scenario->name) {
        status = BIA_ERR_OUT_OF_MEMORY;
        goto cleanup;
    }

    *out_scenario = scenario;
    scenario = NULL;
    return BIA_OK;

cleanup:
    bia_scenario_destroy(&scenario);
    return status;
}

void bia_scenario_destroy(bia_scenario_t **scenario)
{
    size_t i;

    if (!scenario || !*scenario) {
        return;
    }

    for (i = 0; i < (*scenario)->count; ++i) {
        free((*scenario)->items[i].description);
    }
    free((*scenario)->items);
    free((*scenario)->name);
    free(*scenario);
    *scenario = NULL;
}

bia_status_t bia_scenario_set_params(bia_scenario_t *scenario, const bia_params_t *params)
{
    if (!scenario || !params) {
        return BIA_ERR_NULL_POINTER;
    }
    if (!bia_params_are_valid(params)) {
        return BIA_ERR_INVALID_ARGUMENT;
    }

    scenario->params = *params;
    return BIA_OK;
}

bia_status_t bia_scenario_add_item(bia_scenario_t *scenario,
                                   const char *description,
                                   bia_impact_type_t type,
                                   double unit_rate,
                                   double multiplier)
{
    bia_item_t *tmp = NULL;
    char *description_copy = NULL;
    size_t new_capacity;

    if (!scenario || !description) {
        return BIA_ERR_NULL_POINTER;
    }
    if (type < BIA_IMPACT_RTO_LINEAR || type > BIA_IMPACT_FIXED_RECOVERY) {
        return BIA_ERR_INVALID_ARGUMENT;
    }
    if (!bia_value_is_valid(unit_rate) || !bia_value_is_valid(multiplier)) {
        return BIA_ERR_INVALID_ARGUMENT;
    }

    if (scenario->count == scenario->capacity) {
        new_capacity = scenario->capacity ? scenario->capacity * 2u : 4u;
        if (new_capacity < scenario->capacity ||
            new_capacity > (size_t)-1 / sizeof(*scenario->items)) {
            return BIA_ERR_OUT_OF_MEMORY;
        }
        tmp = realloc(scenario->items, new_capacity * sizeof(*scenario->items));
        if (!tmp) {
            return BIA_ERR_OUT_OF_MEMORY;
        }
        scenario->items = tmp;
        scenario->capacity = new_capacity;
    }

    description_copy = bia_strdup(description);
    if (!description_copy) {
        return BIA_ERR_OUT_OF_MEMORY;
    }

    scenario->items[scenario->count].description = description_copy;
    scenario->items[scenario->count].type = type;
    scenario->items[scenario->count].unit_rate = unit_rate;
    scenario->items[scenario->count].multiplier = multiplier;
    ++scenario->count;
    return BIA_OK;
}

bia_status_t bia_scenario_remove_item(bia_scenario_t *scenario, size_t index)
{
    if (!scenario) {
        return BIA_ERR_NULL_POINTER;
    }
    if (index >= scenario->count) {
        return BIA_ERR_INDEX_OUT_OF_BOUNDS;
    }

    free(scenario->items[index].description);
    if (index + 1u < scenario->count) {
        memmove(&scenario->items[index], &scenario->items[index + 1u],
                (scenario->count - index - 1u) * sizeof(*scenario->items));
    }
    --scenario->count;
    return BIA_OK;
}

bia_status_t bia_scenario_clone(const bia_scenario_t *src, bia_scenario_t **out_dst)
{
    bia_status_t status = BIA_OK;
    bia_scenario_t *clone = NULL;
    size_t count = 0;
    size_t i;

    if (!src || !out_dst) {
        return BIA_ERR_NULL_POINTER;
    }

    status = bia_scenario_create(src->name, &clone);
    if (status != BIA_OK) {
        return status;
    }

    status = bia_scenario_set_params(clone, &src->params);
    if (status != BIA_OK) {
        goto cleanup;
    }

    status = bia_scenario_item_count(src, &count);
    if (status != BIA_OK) {
        goto cleanup;
    }

    for (i = 0; i < count; ++i) {
        const char *description = NULL;
        bia_impact_type_t type = BIA_IMPACT_RTO_LINEAR;
        double unit_rate = 0.0;
        double multiplier = 0.0;

        status = bia_scenario_item_at(src, i, &description, &type,
                                      &unit_rate, &multiplier);
        if (status != BIA_OK) {
            goto cleanup;
        }
        status = bia_scenario_add_item(clone, description, type, unit_rate, multiplier);
        if (status != BIA_OK) {
            goto cleanup;
        }
    }

    *out_dst = clone;
    clone = NULL;
    return BIA_OK;

cleanup:
    bia_scenario_destroy(&clone);
    return status;
}

bia_status_t bia_scenario_name(const bia_scenario_t *scenario, const char **out_name)
{
    if (!scenario || !out_name) {
        return BIA_ERR_NULL_POINTER;
    }
    *out_name = scenario->name;
    return BIA_OK;
}

bia_status_t bia_scenario_params(const bia_scenario_t *scenario, bia_params_t *out_params)
{
    if (!scenario || !out_params) {
        return BIA_ERR_NULL_POINTER;
    }
    *out_params = scenario->params;
    return BIA_OK;
}

bia_status_t bia_scenario_item_count(const bia_scenario_t *scenario, size_t *out_count)
{
    if (!scenario || !out_count) {
        return BIA_ERR_NULL_POINTER;
    }
    *out_count = scenario->count;
    return BIA_OK;
}

bia_status_t bia_scenario_item_at(const bia_scenario_t *scenario,
                                  size_t index,
                                  const char **out_description,
                                  bia_impact_type_t *out_type,
                                  double *out_unit_rate,
                                  double *out_multiplier)
{
    if (!scenario || !out_description || !out_type || !out_unit_rate || !out_multiplier) {
        return BIA_ERR_NULL_POINTER;
    }
    if (index >= scenario->count) {
        return BIA_ERR_INDEX_OUT_OF_BOUNDS;
    }

    *out_description = scenario->items[index].description;
    *out_type = scenario->items[index].type;
    *out_unit_rate = scenario->items[index].unit_rate;
    *out_multiplier = scenario->items[index].multiplier;
    return BIA_OK;
}
