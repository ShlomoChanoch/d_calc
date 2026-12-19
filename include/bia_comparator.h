#ifndef BIA_COMPARATOR_H
#define BIA_COMPARATOR_H

#include "bia_errors.h"
#include "bia_types.h"

/* Linha da tabela comparativa: sem memoria alocada internamente. */
typedef struct {
    char name[128];
    double rto_hours;
    double rpo_hours;
    double sle;
    double ale;
    double dr_annual_cost;
    double annual_balance;
    double roi_percent;
    bia_viability_t viability;
} bia_comparison_row_t;

/* Cenarios emprestados; out_rows alocado pelo chamador com count linhas.
   Nenhuma alocacao interna e nenhum cenario e modificado ou liberado. */
bia_status_t bia_compare(const bia_scenario_t *const *scenarios,
                         size_t count,
                         bia_comparison_row_t *out_rows);

#endif /* BIA_COMPARATOR_H */
