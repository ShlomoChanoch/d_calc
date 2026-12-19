#include "bia_comparator.h"
#include "bia_engine.h"
#include "bia_errors.h"
#include "bia_scenario.h"

static void bia_copy_name(char destination[128], const char *source)
{
    size_t i = 0;

    while (source[i] != '\0' && i < 127u) {
        destination[i] = source[i];
        ++i;
    }
    destination[i] = '\0';
}

bia_status_t bia_compare(const bia_scenario_t *const *scenarios,
                         size_t count,
                         bia_comparison_row_t *out_rows)
{
    size_t i;

    if (!scenarios || !out_rows) {
        return BIA_ERR_NULL_POINTER;
    }

    for (i = 0; i < count; ++i) {
        const bia_scenario_t *scenario = scenarios[i];
        const char *name = NULL;
        bia_params_t params;
        bia_result_t result;
        bia_status_t status;

        if (!scenario) {
            return BIA_ERR_NULL_POINTER;
        }

        status = bia_calculate(scenario, &result);
        if (status != BIA_OK) {
            return status;
        }
        status = bia_scenario_name(scenario, &name);
        if (status != BIA_OK) {
            return status;
        }
        status = bia_scenario_params(scenario, &params);
        if (status != BIA_OK) {
            return status;
        }

        bia_copy_name(out_rows[i].name, name);
        out_rows[i].rto_hours = params.rto_hours;
        out_rows[i].rpo_hours = params.rpo_hours;
        out_rows[i].sle = result.sle;
        out_rows[i].ale = result.ale;
        out_rows[i].dr_annual_cost = params.dr_annual_cost;
        out_rows[i].annual_balance = result.annual_balance;
        out_rows[i].roi_percent = result.roi_percent;
        out_rows[i].viability = result.viability;
    }
    return BIA_OK;
}
