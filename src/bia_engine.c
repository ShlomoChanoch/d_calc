#include <math.h>

#include "bia_errors.h"
#include "bia_engine.h"
#include "bia_scenario.h"

typedef struct {
    double rto_cost;
    double rpo_cost;
    double sla_cost;
    double fixed_cost;
} bia_breakdown_t;

/* curve_mode = 1: RPO fica fora e custo fixo so entra para h > 0. */
static bia_status_t bia_accumulate(const bia_scenario_t *scenario,
                                   double hours,
                                   int curve_mode,
                                   bia_params_t *out_params,
                                   bia_breakdown_t *out_breakdown)
{
    bia_status_t status = BIA_OK;
    size_t count = 0;
    size_t i;

    if (!out_params || !out_breakdown) {
        return BIA_ERR_NULL_POINTER;
    }

    *out_breakdown = (bia_breakdown_t){0.0, 0.0, 0.0, 0.0};

    status = bia_scenario_params(scenario, out_params);
    if (status != BIA_OK) {
        return status;
    }
    status = bia_scenario_item_count(scenario, &count);
    if (status != BIA_OK) {
        return status;
    }
    if (count == 0) {
        return BIA_ERR_EMPTY_SCENARIO;
    }

    for (i = 0; i < count; ++i) {
        const char *description = NULL;
        bia_impact_type_t type = BIA_IMPACT_RTO_LINEAR;
        double unit_rate = 0.0;
        double multiplier = 0.0;
        double value = 0.0;

        status = bia_scenario_item_at(scenario, i, &description, &type,
                                      &unit_rate, &multiplier);
        if (status != BIA_OK) {
            return status;
        }
        (void)description;
        value = unit_rate * multiplier;

        switch (type) {
        case BIA_IMPACT_RTO_LINEAR:
            out_breakdown->rto_cost += value * hours;
            break;
        case BIA_IMPACT_RPO_LINEAR:
            if (!curve_mode) {
                out_breakdown->rpo_cost += value * out_params->rpo_hours;
            }
            break;
        case BIA_IMPACT_SLA_TRIGGER:
            /* Estritamente maior: em h == gatilho ainda esta dentro do SLA. */
            if (hours > out_params->sla_trigger_hours) {
                out_breakdown->sla_cost += value;
            }
            break;
        case BIA_IMPACT_FIXED_RECOVERY:
            if (!curve_mode || hours > 0.0) {
                out_breakdown->fixed_cost += value;
            }
            break;
        default:
            return BIA_ERR_INVALID_ARGUMENT;
        }
    }
    return BIA_OK;
}

bia_status_t bia_calculate(const bia_scenario_t *scenario, bia_result_t *out_result)
{
    bia_params_t params;
    bia_breakdown_t breakdown;
    bia_status_t status;

    if (!out_result) {
        return BIA_ERR_NULL_POINTER;
    }

    status = bia_scenario_params(scenario, &params);
    if (status != BIA_OK) {
        return status;
    }

    status = bia_accumulate(scenario, params.rto_hours, 0, &params, &breakdown);
    if (status != BIA_OK) {
        return status;
    }

    out_result->total_rto_cost = breakdown.rto_cost;
    out_result->total_rpo_cost = breakdown.rpo_cost;
    out_result->total_sla_cost = breakdown.sla_cost;
    out_result->total_fixed_cost = breakdown.fixed_cost;
    out_result->sle = breakdown.rto_cost + breakdown.rpo_cost +
                      breakdown.sla_cost + breakdown.fixed_cost;
    out_result->ale = out_result->sle * params.aro_rate;
    out_result->annual_balance = out_result->ale - params.dr_annual_cost;
    out_result->roi_percent = params.dr_annual_cost > 0.0
                                  ? (out_result->annual_balance / params.dr_annual_cost) * 100.0
                                  : 0.0;
    out_result->viability = out_result->ale >= params.dr_annual_cost
                                ? BIA_STATUS_VIABLE
                                : BIA_STATUS_REVIEW;
    return BIA_OK;
}

bia_status_t bia_calculate_downtime_curve(const bia_scenario_t *scenario,
                                          const double *hours_steps,
                                          size_t count,
                                          bia_curve_point_t *out_points)
{
    bia_params_t params;
    bia_breakdown_t breakdown;
    bia_status_t status = BIA_OK;
    size_t i;

    if (!scenario || !out_points || (count > 0 && !hours_steps)) {
        return BIA_ERR_NULL_POINTER;
    }
    if (count == 0) {
        return BIA_OK;
    }

    status = bia_scenario_params(scenario, &params);
    if (status != BIA_OK) {
        return status;
    }

    for (i = 0; i < count; ++i) {
        double hours = hours_steps[i];

        if (!isfinite(hours) || hours < 0.0) {
            return BIA_ERR_INVALID_ARGUMENT;
        }

        status = bia_accumulate(scenario, hours, 1, &params, &breakdown);
        if (status != BIA_OK) {
            return status;
        }

        out_points[i].downtime_hours = hours;
        out_points[i].accumulated_cost = breakdown.rto_cost +
                                         breakdown.sla_cost +
                                         breakdown.fixed_cost;
        out_points[i].sla_triggered = hours > params.sla_trigger_hours ? 1 : 0;
    }
    return BIA_OK;
}
