#ifndef BIA_SCENARIO_H
#define BIA_SCENARIO_H

#include "bia_errors.h"
#include "bia_types.h"

/* Ciclo de vida. destroy aceita T** e sempre anula *scenario. */
bia_status_t bia_scenario_create(const char *name, bia_scenario_t **out_scenario);
void         bia_scenario_destroy(bia_scenario_t **scenario);

/* Parametros globais e itens de impacto. */
bia_status_t bia_scenario_set_params(bia_scenario_t *scenario, const bia_params_t *params);
bia_status_t bia_scenario_add_item(bia_scenario_t *scenario,
                                   const char *description,
                                   bia_impact_type_t type,
                                   double unit_rate,
                                   double multiplier);
bia_status_t bia_scenario_remove_item(bia_scenario_t *scenario, size_t index);

/* Copia independente (nome, parametros e itens) para uso da UI. */
bia_status_t bia_scenario_clone(const bia_scenario_t *src, bia_scenario_t **out_dst);

/* Acesso somente-leitura para comparador, I/O e UI. */
bia_status_t bia_scenario_name(const bia_scenario_t *scenario, const char **out_name);
bia_status_t bia_scenario_params(const bia_scenario_t *scenario, bia_params_t *out_params);
bia_status_t bia_scenario_item_count(const bia_scenario_t *scenario, size_t *out_count);
bia_status_t bia_scenario_item_at(const bia_scenario_t *scenario,
                                  size_t index,
                                  const char **out_description,
                                  bia_impact_type_t *out_type,
                                  double *out_unit_rate,
                                  double *out_multiplier);

#endif /* BIA_SCENARIO_H */
