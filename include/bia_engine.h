#ifndef BIA_ENGINE_H
#define BIA_ENGINE_H

#include "bia_errors.h"
#include "bia_types.h"

/* Calcula SLE, ALE, saldo, ROI e viabilidade do cenario. */
bia_status_t bia_calculate(const bia_scenario_t *scenario, bia_result_t *out_result);

/* Curva de downtime: isola o impacto da parada (RTO + SLA + fixo); sem RPO.
   O chamador e dono de out_points, alocado com capacidade para count. */
bia_status_t bia_calculate_downtime_curve(const bia_scenario_t *scenario,
                                          const double *hours_steps,
                                          size_t count,
                                          bia_curve_point_t *out_points);

#endif /* BIA_ENGINE_H */
