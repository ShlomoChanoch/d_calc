#ifndef BIA_IO_H
#define BIA_IO_H

#include "bia_errors.h"
#include "bia_types.h"

/* Importa um cenario de CSV ou JSON simples (detected pela extensao .json).
   Em sucesso, *out_scenario e de propriedade do chamador. */
bia_status_t bia_io_import_scenario(const char *path, bia_scenario_t **out_scenario);

/* Exporta relatorio em CSV ou JSON (formato pela extensao .json). */
bia_status_t bia_io_export_csv(const char *path,
                               const bia_scenario_t *scenario,
                               const bia_result_t *result);
bia_status_t bia_io_export_json(const char *path,
                                const bia_scenario_t *scenario,
                                const bia_result_t *result);

#endif /* BIA_IO_H */
