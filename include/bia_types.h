#ifndef BIA_TYPES_H
#define BIA_TYPES_H

#include <stddef.h>

typedef enum {
    BIA_IMPACT_RTO_LINEAR = 0,
    BIA_IMPACT_RPO_LINEAR,
    BIA_IMPACT_SLA_TRIGGER,
    BIA_IMPACT_FIXED_RECOVERY
} bia_impact_type_t;

typedef enum {
    BIA_STATUS_VIABLE = 0,
    BIA_STATUS_REVIEW
} bia_viability_t;

typedef struct {
    double rto_hours;
    double rpo_hours;
    double aro_rate;
    double sla_trigger_hours;
    double dr_annual_cost;
} bia_params_t;

typedef struct {
    double total_rto_cost;
    double total_rpo_cost;
    double total_sla_cost;
    double total_fixed_cost;
    double sle;
    double ale;
    double annual_balance;
    double roi_percent;
    bia_viability_t viability;
} bia_result_t;

typedef struct {
    double downtime_hours;
    double accumulated_cost;
    int    sla_triggered;
} bia_curve_point_t;

/* Ponteiro opaco: definicao interna em src/bia_scenario.c. */
typedef struct bia_scenario bia_scenario_t;

#endif /* BIA_TYPES_H */
